#include "fdir.h"
#include <string.h>

Fdir::Fdir(Memory& memoryToUse, Node thisNode) : memory(memoryToUse) {
    node = thisNode;
    memoryOk = false;  // we trust nothing until recover() or provision() worked
    activeSlot = RECORD_SLOT_A;
    memset(&record, 0, sizeof(record));
    memset(&counters, 0, sizeof(counters));
}

// ---------------------------------------------------------------- small helpers

// Is this command safe to do twice? All current commands are (0x01 to 0x05).
static bool isReplaySafe(const Record& command) {
    if (command.type == TYPE_TEST_DATA) return true;
    return command.payload[0] >= 0x01 && command.payload[0] <= 0x05;
}

bool Fdir::isFinished() {
    return record.state == STATE_COMPLETED || record.state == STATE_FAILED;
}

bool Fdir::isUncertain() {
    return record.state == STATE_FAILED && record.result[0] == RESULT_UNCERTAIN;
}

// Is there a command that is not finished, or that nobody knows the end of?
bool Fdir::isBusy() {
    if (record.state == STATE_EMPTY) return false;
    return !isFinished() || isUncertain();
}

// Is the memory fine, and is this the command we are working on?
uint8_t Fdir::checkId(uint8_t id) {
    if (!memoryOk) return ERR_STORAGE;
    if (record.state == STATE_EMPTY) return ERR_UNKNOWN_ID;
    if (record.id != id) return ERR_UNKNOWN_ID;
    return ERR_NONE;
}

// Save a new record in the slot that is not active.
// If it fails, the old record is still the truth.
bool Fdir::save(Record& next) {
    uint8_t slot = RECORD_SLOT_A;
    if (activeSlot == RECORD_SLOT_A) slot = RECORD_SLOT_B;

    next.generation = record.generation + 1;
    uint8_t box[RECORD_SIZE];
    encode(next, box);
    if (!saveSlot(memory, slot, box, RECORD_SIZE)) {
        counters.storageErrors++;
        return false;
    }
    activeSlot = slot;
    record = next;
    return true;
}

// ---------------------------------------------------------------- start of the board

bool Fdir::provision() {
    // Never wipe a command that we promised to do.
    if (memoryOk && isBusy()) return false;
    memoryOk = false;

    // First make all the old data invalid.
    for (uint8_t slot = RECORD_SLOT_A; slot <= COUNTER_SLOT_B; slot++) {
        if (!memory.write(slot, 0, &MARKER_INVALID, 1)) return false;
    }

    // Then the counter, and the EMPTY record last.
    if (!saveCounter(COUNTER_SLOT_A, 0)) return false;
    memset(&record, 0, sizeof(record));  // STATE_EMPTY is 0
    activeSlot = RECORD_SLOT_B;          // so that save() uses slot A
    if (!save(record)) return false;

    memset(&counters, 0, sizeof(counters));
    memoryOk = true;
    return true;
}

Action Fdir::recover() {
    memoryOk = false;
    bool found = false;
    uint8_t box[RECORD_SIZE];

    // Look at both slots and keep the newest good one.
    for (uint8_t slot = RECORD_SLOT_A; slot <= RECORD_SLOT_B; slot++) {
        SlotStatus status = readSlot(memory, slot, box, RECORD_SIZE);
        if (status == SLOT_DAMAGED) {
            // Do not use the other slot: we could forget a command we promised to do.
            counters.storageErrors++;
            return ACTION_STOP;
        }
        if (status == SLOT_GOOD) {
            uint32_t generation = getNumber(box + 2);
            if (!found || generation > record.generation) {
                decode(box, record);
                activeSlot = slot;
                found = true;
            }
        }
    }
    if (!found) {
        counters.storageErrors++;
        return ACTION_STOP;  // never provisioned, or everything is lost
    }
    memoryOk = true;

    if (record.state == STATE_EMPTY) return ACTION_WAIT;
    if (record.state == STATE_STORED) return ACTION_START;
    if (isFinished()) return ACTION_REPORT_RESULT;

    // PROCESSING: we started, but did not write down the end.
    if (node == NODE_STM32) return ACTION_ASK_NANO;
    if (isReplaySafe(record)) return ACTION_RUN_AGAIN;

    // Not safe to do twice, and we do not know if it was done.
    uint8_t result[3] = {RESULT_UNCERTAIN, record.payload[0], ERR_UNCERTAIN};
    if (saveResult(result, 3) != ERR_NONE) {
        memoryOk = false;  // we could not write it down, so block everything
        return ACTION_STOP;
    }
    return ACTION_REPORT_RESULT;
}

// ---------------------------------------------------------------- a command arrives

// The questions of the guide, in the same order. Stop at the first match.
Answer Fdir::accept(uint8_t id, uint8_t type, const uint8_t* payload, uint8_t length) {
    // 1. Is my memory damaged?
    if (!memoryOk) return {false, ERR_STORAGE};

    // The communication code should already have checked these three.
    if (id == NO_ID) return {false, ERR_INVALID_COMMAND};
    if (type != TYPE_TC && type != TYPE_TEST_DATA) return {false, ERR_INVALID_COMMAND};
    if (length == 0 || length > MAX_PAYLOAD) return {false, ERR_INVALID_LENGTH};

    // 2. If I am EMPTY, any ID is fine. Otherwise compare with what I have.
    if (record.state != STATE_EMPTY) {
        if (id == record.id) {
            bool same = type == record.type && length == record.payloadLength &&
                        memcmp(payload, record.payload, length) == 0;
            if (same) return {true, 0x01};     // 3. duplicate: do not execute again
            return {false, ERR_ID_CONFLICT};   // 4. same ID, different data
        }
        if (id < record.id) return {false, ERR_UNKNOWN_ID};              // 5. old ID
        if (isBusy()) return {false, ERR_BUSY};                          // 6. busy
    }

    // 7. It is new and I am free: save it.
    Record next;
    memset(&next, 0, sizeof(next));
    next.id = id;
    next.type = type;
    next.payloadLength = length;
    next.state = STATE_STORED;
    memcpy(next.payload, payload, length);
    if (!save(next)) return {false, ERR_STORAGE};
    return {true, 0x00};
}

uint8_t Fdir::retrieve(uint8_t id, Record& command) {
    uint8_t error = checkId(id);
    if (error != ERR_NONE) return error;

    uint8_t box[RECORD_SIZE];
    if (readSlot(memory, activeSlot, box, RECORD_SIZE) != SLOT_GOOD) {
        counters.storageErrors++;
        memoryOk = false;  // execute nothing from now on
        return ERR_STORAGE;
    }
    decode(box, command);
    return ERR_NONE;
}

// ---------------------------------------------------------------- working on a command

uint8_t Fdir::markProcessing(uint8_t id) {
    uint8_t error = checkId(id);
    if (error != ERR_NONE) return error;
    if (record.state == STATE_PROCESSING) return ERR_NONE;  // already saved, for example after a restart
    if (record.state != STATE_STORED) return ERR_UNKNOWN_ID;  // already finished: do not execute

    Record next = record;
    next.state = STATE_PROCESSING;
    if (!save(next)) return ERR_STORAGE;
    return ERR_NONE;
}

uint8_t Fdir::markFinalTxPossible(uint8_t id) {
    uint8_t error = checkId(id);
    if (error != ERR_NONE) return error;
    if (record.state != STATE_PROCESSING) return ERR_UNKNOWN_ID;
    if (record.flags & FLAG_FINAL_FRAME_MAYBE_SENT) return ERR_NONE;  // already saved

    Record next = record;
    next.flags = next.flags | FLAG_FINAL_FRAME_MAYBE_SENT;
    if (!save(next)) return ERR_STORAGE;
    return ERR_NONE;
}

// ---------------------------------------------------------------- results

// Result code 0x00 becomes COMPLETED, everything else becomes FAILED.
uint8_t Fdir::saveResult(const uint8_t* result, uint8_t length) {
    if (length < 2 || length > MAX_RESULT) return ERR_INVALID_LENGTH;

    Record next = record;
    next.state = STATE_FAILED;
    if (result[0] == RESULT_SUCCESS) next.state = STATE_COMPLETED;
    next.resultLength = length;
    memset(next.result, 0, MAX_RESULT);
    memcpy(next.result, result, length);

    for (uint8_t attempt = 0; attempt < SAVE_RESULT_ATTEMPTS; attempt++) {
        if (save(next)) return ERR_NONE;
    }
    return ERR_STORAGE;  // the state is unchanged, so we stay busy
}

uint8_t Fdir::complete(uint8_t id, const uint8_t* result, uint8_t length) {
    uint8_t error = checkId(id);
    if (error != ERR_NONE) return error;
    if (isUncertain()) return ERR_UNCERTAIN;  // only reconcile() may change this
    if (isFinished()) {
        // The result was sent twice. Keep the first one, and report it if they differ.
        bool same = length == record.resultLength && memcmp(result, record.result, length) == 0;
        if (same) return ERR_NONE;
        return ERR_ID_CONFLICT;
    }
    if (record.state != STATE_PROCESSING) return ERR_UNKNOWN_ID;
    return saveResult(result, length);
}

uint8_t Fdir::giveUp(uint8_t id, bool lastFrameMaybeQueued) {
    uint8_t error = checkId(id);
    if (error != ERR_NONE) return error;  // with ERR_STORAGE, tell the ground "uncertain"
    if (record.state != STATE_PROCESSING) return ERR_UNKNOWN_ID;

    uint8_t command = record.payload[0];
    if (record.type == TYPE_TEST_DATA) command = 0x00;

    // Only "certainly not executed" if the last frame can never have left.
    bool maybeSent = record.flags & FLAG_FINAL_FRAME_MAYBE_SENT;
    if (maybeSent || lastFrameMaybeQueued) {
        uint8_t uncertain[3] = {RESULT_UNCERTAIN, command, ERR_UNCERTAIN};
        return saveResult(uncertain, 3);
    }
    uint8_t failure[3] = {RESULT_CONFIRMED_FAILURE, command, ERR_LINK_TIMEOUT};
    return saveResult(failure, 3);
}

uint8_t Fdir::reconcile(uint8_t id, const uint8_t* result, uint8_t length) {
    uint8_t error = checkId(id);
    if (error != ERR_NONE) return error;
    if (!isUncertain()) return ERR_UNKNOWN_ID;                  // nothing to clear up
    if (result[0] == RESULT_UNCERTAIN) return ERR_UNCERTAIN;    // that is not an answer
    return saveResult(result, length);
}

uint8_t Fdir::getResult(uint8_t id, uint8_t* result, uint8_t& length) {
    length = 0;
    uint8_t error = checkId(id);
    if (error != ERR_NONE) return error;
    if (!isFinished()) return ERR_BUSY;
    length = record.resultLength;
    memcpy(result, record.result, length);
    return ERR_NONE;
}

uint8_t Fdir::lastId() {
    if (!memoryOk || record.state == STATE_EMPTY) return NO_ID;
    return record.id;
}

// ---------------------------------------------------------------- reset counter

bool Fdir::saveCounter(uint8_t slot, uint32_t count) {
    uint8_t box[COUNTER_SIZE] = {0};
    box[1] = LAYOUT_VERSION;
    putNumber(box + 2, count);
    return saveSlot(memory, slot, box, COUNTER_SIZE);
}

bool Fdir::recordReset() {
    bool found = false;
    uint32_t count = 0;
    uint8_t newSlot = COUNTER_SLOT_A;
    uint8_t box[COUNTER_SIZE];

    // Take the highest valid count, and remember the other slot.
    for (uint8_t slot = COUNTER_SLOT_A; slot <= COUNTER_SLOT_B; slot++) {
        if (readSlot(memory, slot, box, COUNTER_SIZE) == SLOT_GOOD) {
            uint32_t savedCount = getNumber(box + 2);
            if (!found || savedCount > count) {
                count = savedCount;
                newSlot = COUNTER_SLOT_A;
                if (slot == COUNTER_SLOT_A) newSlot = COUNTER_SLOT_B;
                found = true;
            }
        }
    }
    if (found) counters.resets = count + 1;
    if (!found || !saveCounter(newSlot, count + 1)) {
        counters.storageErrors++;
        return false;
    }
    return true;
}
