// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "wp4_store.h"
#include <string.h>
#include "can_frame.h"

// ==========================================================
// VALIDATION
// ==========================================================

// What this program needs from Lucho's code. If a new version of his files differs, the build
// stops here with the reason, instead of failing on the board. A renamed or removed function
// stops the build further down in this file. tools/take_updates.py brings in his new versions.

// Both files took these values from the same ICD. [WP4-CODE config.h "Error codes (from the ICD)"]
static_assert(ERR_STORAGE == icd::ERR_STORAGE && ERR_BUSY == icd::ERR_BUSY &&
              ERR_UNKNOWN_ID == icd::ERR_UNKNOWN_ID && ERR_ID_CONFLICT == icd::ERR_ID_CONFLICT &&
              ERR_NONE == icd::ERR_NONE, "WP4 error codes differ from icd.h");
static_assert(TYPE_TC == icd::TYPE_TC && TYPE_TEST_DATA == icd::TYPE_TEST_DATA,
              "WP4 packet types differ from icd.h");
static_assert(MAX_RESULT == icd::MAX_RESULT && MAX_PAYLOAD == icd::MAX_PAYLOAD,
              "WP4 sizes differ from icd.h");

// The place and form of the saved data.
// [WP4-CODE config.h "EEPROM: slots start at address 0, 136, 272 and 280."]
static_assert(LAYOUT_VERSION == 1, "WP4 has a new LAYOUT_VERSION. Saved data of the old version is "
              "refused. Change this line, then prepare the memory again with storage_check, letter p");
static_assert(RECORD_SIZE == 136 && COUNTER_SIZE == 8, "WP4 record sizes changed. Check the "
              "addresses in uno_eeprom.h and the stack (README), then change this line");
static_assert(RECORD_SLOT_A == 0 && RECORD_SLOT_B == 1 && COUNTER_SLOT_A == 2 && COUNTER_SLOT_B == 3,
              "WP4 slots changed. Check start() in uno_eeprom.h, then change this line");
// [P-28] The watchdog time was calculated for three tries.
static_assert(SAVE_RESULT_ATTEMPTS <= 3, "WP4 saves a result more often. Check WATCHDOG_TIME (P-28)");

// [WP4-README "One save uses about 270 bytes of stack. Abhi must check that this fits on the Nano."]
// If the compiler merges two steps into one function, their memory adds up, and too little RAM
// is left. This keeps each step in its own function.
#define SEPARATE_STACK __attribute__((noinline))

// ==========================================================
// START-UP
// ==========================================================

// NODE_NANO tells WP4 which board this is. [WP4-CODE fdir.h "enum Node { NODE_STM32, NODE_NANO };"]
Wp4Store::Wp4Store(Memory& memory)
    : fdir_(memory, NODE_NANO), msgId_(icd::MSG_ID_NONE), lastSeq_(0), pending_(false) {}

// [WP4-README "At every start: recover() and recordReset(). Do what recover() answers."]
bool Wp4Store::begin() {
    const Action action = fdir_.recover();
    // If this fails, WP4 counts a storage error. Commands can still be handled.
    fdir_.recordReset();
    msgId_ = icd::MSG_ID_NONE;
    lastSeq_ = 0;
    pending_ = false;
    if (action == ACTION_STOP) return false;  // [WP4-CODE fdir.h "memory is damaged or not provisioned: execute nothing"]
    if (action == ACTION_WAIT) return true;   // [WP4-CODE fdir.h "no command yet"]

    // [OWN] WP4 holds a command, but has no function that tells its ID. getResult() answers
    // "unknown" for every ID except that one, from RAM
    // [WP4-CODE fdir.cpp "if (record.id != id) return ERR_UNKNOWN_ID;"].
    // If Lucho adds a function for the ID, it can replace this loop.
    uint8_t result[MAX_RESULT];
    uint8_t length;
    uint8_t id = 0;
    while (id < icd::MSG_ID_NONE && fdir_.getResult(id, result, length) == ERR_UNKNOWN_ID) id++;
    msgId_ = id;

    if (load(0) != ERR_NONE) return false;  // for lastSeq_
    // [WP4-CODE fdir.h "STORED: retrieve the command and start it"] and
    // [WP4-CODE fdir.h "Nano, PROCESSING: do the same command again"]
    pending_ = action == ACTION_START || action == ACTION_RUN_AGAIN;
    return true;
}

// ==========================================================
// SAVE AND START A COMMAND
// ==========================================================

// [WP4-README "A command arrives: accept(). Send the ACK or NACK that it returns."]
SEPARATE_STACK CommandStore::Decision Wp4Store::offer(uint8_t type, uint8_t msgId, const uint8_t* payload,
                                       uint8_t length, uint8_t& error) {
    const Answer answer = fdir_.accept(msgId, type, payload, length);
    if (!answer.ack) {
        error = answer.code;
        return REFUSED;
    }
    // [WP4-CODE fdir.h "send ACK_STORED, code is 0x00 (new) or 0x01 (duplicate)."]
    if (answer.code != 0) return STORED_DUPLICATE;
    msgId_ = msgId;
    lastSeq_ = (uint8_t)(frameCount(length) - 1);
    pending_ = true;
    return STORED_NEW;
}

// [WP4-CODE fdir.h "Read the command again from memory and check it, just before using it."]
SEPARATE_STACK uint8_t Wp4Store::load(StoredCommand* command) {
    Record record;
    const uint8_t error = fdir_.retrieve(msgId_, record);
    if (error != ERR_NONE) return error;
    lastSeq_ = (uint8_t)(frameCount(record.payloadLength) - 1);
    if (command) {
        command->type = record.type;
        command->msgId = record.id;
        command->length = record.payloadLength;
        memcpy(command->payload, record.payload, sizeof(command->payload));
    }
    return ERR_NONE;
}

// [WP4-CODE fdir.h "Save "I started". If this fails, do not execute."]
SEPARATE_STACK uint8_t Wp4Store::markStarted() { return fdir_.markProcessing(msgId_); }

// [WP4-README "retrieve(), then markProcessing(). If either one fails, do not execute."]
// The command then stays pending: it is tried again when the STM32 repeats it [P-24], or after a
// reset.
CommandStore::Pending Wp4Store::takePending(StoredCommand& command) {
    if (!pending_) return NOTHING;
    if (load(&command) != ERR_NONE) return FAULT;
    if (markStarted() != ERR_NONE) return FAULT;
    pending_ = false;
    return READY;
}

// ==========================================================
// RESULTS
// ==========================================================

// [WP4-README "complete() with the result, then send it."]
SEPARATE_STACK bool Wp4Store::saveResult(uint8_t msgId, const uint8_t* result, uint8_t length) {
    return fdir_.complete(msgId, result, length) == ERR_NONE;
}

// [WP4-README "also call getResult(): if there is a result, send it."]
CommandStore::Lookup Wp4Store::findResult(uint8_t msgId, uint8_t* result, uint8_t& length,
                                          uint8_t& lastSeq) {
    switch (fdir_.getResult(msgId, result, length)) {
        case ERR_NONE:
            lastSeq = lastSeq_;
            return FOUND;
        case ERR_BUSY:
            return BUSY;
        case ERR_STORAGE:
            return UNREADABLE;
        default:
            return UNKNOWN;
    }
}

// ==========================================================
// STATE FOR THE TELEMETRY
// ==========================================================

// One record at most: [WP4 "One holds the good record."]. It is pending while WP4 has no result
// for it [WP4-CODE fdir.cpp "if (!isFinished()) return ERR_BUSY;"].
uint16_t Wp4Store::pendingRecords() {
    uint8_t result[MAX_RESULT];
    uint8_t length;
    return fdir_.getResult(msgId_, result, length) == ERR_BUSY ? 1 : 0;
}

// FF is never a command ID, so WP4 answers "unknown", unless its memory is damaged:
// [WP4-CODE fdir.cpp "if (!memoryOk) return ERR_STORAGE;"]
bool Wp4Store::damaged() {
    uint8_t result[MAX_RESULT];
    uint8_t length;
    return fdir_.getResult(icd::MSG_ID_NONE, result, length) == ERR_STORAGE;
}
