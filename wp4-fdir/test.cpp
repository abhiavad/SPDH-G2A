// Runs every test on fake Flash and on fake EEPROM.
// A restart  = make a new Fdir on the same fake memory.
// A power cut = the fake memory stops after N bytes. We try every N.
#include <stdio.h>
#include "fake_memory.h"
#include "fdir.h"

int checksDone = 0;
int checksFailed = 0;

void check(bool ok, const char* what) {
    checksDone++;
    if (!ok) {
        checksFailed++;
        printf("    WRONG: %s\n", what);
    }
}

void checkAnswer(Answer answer, bool ack, uint8_t code, const char* what) {
    check(answer.ack == ack && answer.code == code, what);
}

// Our own "random" numbers. rand() gives other numbers on another computer, and then
// the number of checks would differ too.
uint32_t randomState = 4901;

int randomNumber(int limit) {  // 0 to limit - 1
    randomState = randomState * 1103515245 + 12345;
    return (randomState >> 16) % limit;
}

// Commands and results that we use in the tests.
const uint8_t OUTPUT_ON[3] = {0x03, 0x00, 0x01};
const uint8_t OUTPUT_OFF[3] = {0x03, 0x00, 0x00};
const uint8_t RESULT_ON[4] = {0x00, 0x03, 0x00, 0x01};

// Bring a command to a certain state.
void store(Fdir& fdir, uint8_t id) {
    checkAnswer(fdir.accept(id, TYPE_TC, OUTPUT_ON, 3), true, 0x00, "new command is accepted");
}
void start(Fdir& fdir, uint8_t id) {
    store(fdir, id);
    check(fdir.markProcessing(id) == ERR_NONE, "processing is saved");
}
void finish(Fdir& fdir, uint8_t id) {
    start(fdir, id);
    check(fdir.complete(id, RESULT_ON, 4) == ERR_NONE, "result is saved");
}

// ---------------------------------------------------------------- storage

void testCrcAndExample(bool) {
    check(crc16((const uint8_t*)"123456789", 9) == 0x29B1, "CRC of 123456789");

    // The worked example of the guide: ID 1, SET_OUTPUT 0 ON, generation 7, STORED.
    Record record;
    memset(&record, 0, sizeof(record));
    record.generation = 7;
    record.id = 1;
    record.type = TYPE_TC;
    record.payloadLength = 3;
    record.state = STATE_STORED;
    memcpy(record.payload, OUTPUT_ON, 3);

    FakeMemory memory(false);
    uint8_t box[RECORD_SIZE];
    encode(record, box);
    check(saveSlot(memory, 0, box, RECORD_SIZE), "example is saved");

    uint8_t expected[RECORD_SIZE] = {0xA5, 0x01, 0, 0, 0, 7, 1, 1, 3, 1, 3, 0, 1};
    expected[134] = 0xAA;
    expected[135] = 0xAF;
    check(memcmp(memory.cells[0], expected, RECORD_SIZE) == 0, "example gives the same 136 bytes");
}

void testFakeMemory(bool isFlash) {
    FakeMemory memory(isFlash);
    uint8_t first = 0xA5, second = 0xF0;
    memory.write(0, 0, &first, 1);
    memory.write(0, 0, &second, 1);
    check(memory.cells[0][0] == (isFlash ? 0xA0 : 0xF0), "writing 0xF0 over 0xA5");
}

void testSaveAndReadBack(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    check(fdir.provision(), "provision");

    uint8_t text[100];  // the longest payload
    for (int i = 0; i < 100; i++) text[i] = '0' + i % 10;
    checkAnswer(fdir.accept(1, TYPE_TEST_DATA, text, 100), true, 0x00, "100 characters accepted");

    Fdir restarted(memory, NODE_NANO);
    check(restarted.recover() == ACTION_START, "after a restart the command is still there");
    Record command;
    check(restarted.retrieve(1, command) == ERR_NONE, "retrieve");
    check(command.payloadLength == 100 && memcmp(command.payload, text, 100) == 0, "same data");
    check(command.type == TYPE_TEST_DATA, "same type");
}

void testPowerCutDuringSave(bool isFlash) {
    int cut = 0;
    bool saved = false;
    while (!saved) {
        FakeMemory memory(isFlash);
        Fdir fdir(memory, NODE_NANO);
        fdir.provision();
        finish(fdir, 1);
        finish(fdir, 2);  // now both slots have been used

        memory.bytesUntilPowerCut = cut;
        saved = fdir.accept(3, TYPE_TC, OUTPUT_OFF, 3).ack;
        memory.bytesUntilPowerCut = -1;  // the power is back

        Fdir restarted(memory, NODE_NANO);
        Action action = restarted.recover();
        Record command;
        if (action == ACTION_START) {
            check(restarted.retrieve(3, command) == ERR_NONE, "new record is complete");
            check(memcmp(command.payload, OUTPUT_OFF, 3) == 0, "new record has the new data");
        } else {
            check(!saved, "an acknowledged command is never lost");
            check(action == ACTION_REPORT_RESULT, "old record still works");
            check(restarted.retrieve(2, command) == ERR_NONE, "old record is complete");
        }
        cut++;
    }
    check(cut > 137, "we really tried a power cut at every byte");
}

void testDamagedRecord(bool isFlash) {
    // Flip each bit of bytes 1 to 135: every field and the CRC.
    for (int bit = 8; bit < 136 * 8; bit++) {
        FakeMemory memory(isFlash);
        Fdir fdir(memory, NODE_NANO);
        fdir.provision();   // slot A
        store(fdir, 1);     // slot B
        memory.cells[1][bit / 8] ^= 1 << (bit % 8);

        Record command;
        check(fdir.retrieve(1, command) == ERR_STORAGE, "damage is found just before using it");

        Fdir restarted(memory, NODE_NANO);
        check(restarted.recover() == ACTION_STOP, "damage is found after a restart");
        checkAnswer(restarted.accept(2, TYPE_TC, OUTPUT_ON, 3), false, ERR_STORAGE, "NACK 0x0D");
        check(restarted.markProcessing(1) == ERR_STORAGE, "nothing is executed");
    }
}

void testDriverError(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    memory.failNextWrite = true;
    checkAnswer(fdir.accept(1, TYPE_TC, OUTPUT_ON, 3), false, ERR_STORAGE, "write error gives 0x0D");
    check(fdir.counters.storageErrors == 1, "storage error is counted");
    memory.failNextRead = true;
    checkAnswer(fdir.accept(1, TYPE_TC, OUTPUT_ON, 3), false, ERR_STORAGE, "read error gives 0x0D");
    store(fdir, 1);  // the next try works

    memory.failNextWrite = true;
    check(fdir.markProcessing(1) == ERR_STORAGE, "PROCESSING not saved: do not execute");
    check(fdir.markProcessing(1) == ERR_NONE, "second try");
    memory.failNextWrite = true;
    check(fdir.complete(1, RESULT_ON, 4) == ERR_NONE, "saving a result is tried again");
}

void testResultCannotBeSaved(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    start(fdir, 1);
    memory.bytesUntilPowerCut = 0;  // nothing works any more
    check(fdir.complete(1, RESULT_ON, 4) == ERR_STORAGE, "report 0x0D");
    memory.bytesUntilPowerCut = -1;
    check(fdir.counters.storageErrors == 3, "tried 3 times");
    checkAnswer(fdir.accept(2, TYPE_TC, OUTPUT_ON, 3), false, ERR_BUSY, "stay busy");
}

// ---------------------------------------------------------------- accept()

void testNotProvisioned(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    check(fdir.recover() == ACTION_STOP, "a new chip is not the same as EMPTY");
    check(!fdir.recordReset(), "no counter either");
    checkAnswer(fdir.accept(0, TYPE_TC, OUTPUT_ON, 3), false, ERR_STORAGE, "NACK 0x0D");
}

void testFirstIdZero(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    Fdir empty(memory, NODE_NANO);
    check(empty.recover() == ACTION_WAIT, "EMPTY: wait");
    store(empty, 0);
    Fdir restarted(memory, NODE_NANO);
    check(restarted.recover() == ACTION_START, "ID 0 is a real command");
    checkAnswer(restarted.accept(0, TYPE_TC, OUTPUT_ON, 3), true, 0x01, "and has a duplicate");
}

void testDuplicateAndOldIds(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    finish(fdir, 5);

    Fdir restarted(memory, NODE_NANO);
    check(restarted.recover() == ACTION_REPORT_RESULT, "finished: report, do not repeat");
    checkAnswer(restarted.accept(5, TYPE_TC, OUTPUT_ON, 3), true, 0x01, "same ID, same data");
    checkAnswer(restarted.accept(5, TYPE_TC, OUTPUT_OFF, 3), false, ERR_ID_CONFLICT, "same ID, other data");
    checkAnswer(restarted.accept(4, TYPE_TC, OUTPUT_ON, 3), false, ERR_UNKNOWN_ID, "lower ID");
    check(restarted.markProcessing(5) == ERR_UNKNOWN_ID, "a finished command cannot start again");

    uint8_t result[MAX_RESULT];
    uint8_t length;
    check(restarted.getResult(5, result, length) == ERR_NONE, "result is available");
    check(length == 4 && memcmp(result, RESULT_ON, 4) == 0, "result is the same");
    check(restarted.getResult(6, result, length) == ERR_UNKNOWN_ID, "result of an unknown ID");
    checkAnswer(restarted.accept(6, TYPE_TC, OUTPUT_ON, 3), true, 0x00, "next command");
    check(restarted.getResult(6, result, length) == ERR_BUSY, "result is not there yet");
}

void testLastId(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    check(fdir.lastId() == NO_ID, "no ID before the memory is checked");
    fdir.provision();
    check(fdir.lastId() == NO_ID, "no ID while EMPTY");
    store(fdir, 0);
    check(fdir.lastId() == 0, "ID 0 is a real ID");
    fdir.markProcessing(0);
    fdir.complete(0, RESULT_ON, 4);
    store(fdir, 7);
    fdir.accept(3, TYPE_TC, OUTPUT_ON, 3);  // refused: old ID
    check(fdir.lastId() == 7, "a refused command changes nothing");

    Fdir restarted(memory, NODE_NANO);
    restarted.recover();
    check(restarted.lastId() == 7, "the ID is known after a restart");

    memory.failNextRead = true;
    Fdir damaged(memory, NODE_NANO);
    damaged.recover();
    check(damaged.lastId() == NO_ID, "no ID when the memory is damaged");
}

void testBusy(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    store(fdir, 1);
    checkAnswer(fdir.accept(2, TYPE_TC, OUTPUT_OFF, 3), false, ERR_BUSY, "busy while STORED");
    fdir.markProcessing(1);
    checkAnswer(fdir.accept(2, TYPE_TC, OUTPUT_OFF, 3), false, ERR_BUSY, "busy while PROCESSING");
    Record command;
    fdir.retrieve(1, command);
    check(memcmp(command.payload, OUTPUT_ON, 3) == 0, "nothing was overwritten");
}

void testBadInput(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    uint8_t tooLong[101] = {0};
    checkAnswer(fdir.accept(1, TYPE_TC, tooLong, 101), false, ERR_INVALID_LENGTH, "101 bytes");
    checkAnswer(fdir.accept(1, TYPE_TC, tooLong, 0), false, ERR_INVALID_LENGTH, "0 bytes");
    checkAnswer(fdir.accept(0xFF, TYPE_TC, OUTPUT_ON, 3), false, ERR_INVALID_COMMAND, "ID FF");
    checkAnswer(fdir.accept(1, 0x05, OUTPUT_ON, 3), false, ERR_INVALID_COMMAND, "telemetry is not a command");
}

void testProvisionWhileBusy(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_STM32);
    fdir.provision();
    store(fdir, 1);
    check(!fdir.provision(), "refused while STORED");
    fdir.markProcessing(1);
    check(!fdir.provision(), "refused while PROCESSING");
    fdir.giveUp(1, true);
    check(!fdir.provision(), "refused after an uncertain result");
    fdir.reconcile(1, RESULT_ON, 4);
    check(fdir.provision(), "allowed when the command is finished");

    // A person must be able to repair a damaged memory.
    store(fdir, 1);
    memory.cells[1][20] ^= 1;
    Fdir restarted(memory, NODE_STM32);
    check(restarted.recover() == ACTION_STOP, "memory is damaged");
    check(restarted.provision(), "allowed when the memory is damaged");
    store(restarted, 1);
}

void testResultSentTwice(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_STM32);
    fdir.provision();
    finish(fdir, 1);
    const uint8_t RESULT_OFF[4] = {0x00, 0x03, 0x00, 0x00};
    check(fdir.complete(1, RESULT_ON, 4) == ERR_NONE, "the same result again is fine");
    check(fdir.complete(1, RESULT_OFF, 4) == ERR_ID_CONFLICT, "a different result is reported");
    uint8_t result[MAX_RESULT];
    uint8_t length;
    fdir.getResult(1, result, length);
    check(memcmp(result, RESULT_ON, 4) == 0, "the first result is kept");
}

// ---------------------------------------------------------------- restart while PROCESSING

void testRestartNano(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    start(fdir, 1);
    Fdir restarted(memory, NODE_NANO);
    check(restarted.recover() == ACTION_RUN_AGAIN, "run the same command again");
    check(restarted.markProcessing(1) == ERR_NONE, "same ID");
    check(restarted.complete(1, RESULT_ON, 4) == ERR_NONE, "and finish it");
}

void testRestartNotReplaySafe(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    uint8_t fireThruster[2] = {0x63, 0x02};  // invented command
    fdir.accept(1, TYPE_TC, fireThruster, 2);
    fdir.markProcessing(1);

    Fdir restarted(memory, NODE_NANO);
    check(restarted.recover() == ACTION_REPORT_RESULT, "do not run it again");
    uint8_t result[MAX_RESULT];
    uint8_t length;
    restarted.getResult(1, result, length);
    check(result[0] == RESULT_UNCERTAIN && result[2] == ERR_UNCERTAIN, "result 0x04, error 0x14");
}

void testUncertainCannotBeSaved(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_NANO);
    fdir.provision();
    uint8_t fireThruster[2] = {0x63, 0x02};  // invented command
    fdir.accept(1, TYPE_TC, fireThruster, 2);
    fdir.markProcessing(1);

    memory.failAllWrites = true;
    Fdir restarted(memory, NODE_NANO);
    check(restarted.recover() == ACTION_STOP, "cannot write down 0x04: stop");
    memory.failAllWrites = false;
    check(restarted.markProcessing(1) == ERR_STORAGE, "the command may not run again");
}

// ---------------------------------------------------------------- the Nano is silent

void testGiveUp(bool isFlash) {
    // flag saved?  last frame maybe queued?  expected result
    struct Case { bool flag; bool queued; uint8_t expected; };
    Case cases[4] = {
        {false, false, RESULT_CONFIRMED_FAILURE},
        {false, true, RESULT_UNCERTAIN},
        {true, false, RESULT_UNCERTAIN},
        {true, true, RESULT_UNCERTAIN},
    };
    for (int i = 0; i < 4; i++) {
        FakeMemory memory(isFlash);
        Fdir fdir(memory, NODE_STM32);
        fdir.provision();
        start(fdir, 1);
        if (cases[i].flag) check(fdir.markFinalTxPossible(1) == ERR_NONE, "flag is saved");

        // The STM32 restarts here. The flag must survive.
        Fdir restarted(memory, NODE_STM32);
        check(restarted.recover() == ACTION_ASK_NANO, "ask the Nano, same ID");
        check(restarted.giveUp(1, cases[i].queued) == ERR_NONE, "give up");

        Fdir again(memory, NODE_STM32);
        again.recover();
        uint8_t result[MAX_RESULT];
        uint8_t length;
        again.getResult(1, result, length);
        check(result[0] == cases[i].expected, "0x03 or 0x04");
        if (cases[i].expected == RESULT_UNCERTAIN) {
            checkAnswer(again.accept(2, TYPE_TC, OUTPUT_ON, 3), false, ERR_BUSY, "0x04 blocks new IDs");
        } else {
            checkAnswer(again.accept(2, TYPE_TC, OUTPUT_ON, 3), true, 0x00, "0x03 does not block");
        }
    }
}

void testReconcile(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_STM32);
    fdir.provision();
    start(fdir, 1);
    fdir.markFinalTxPossible(1);
    fdir.giveUp(1, false);
    check(fdir.complete(1, RESULT_ON, 4) == ERR_UNCERTAIN, "complete() may not clear a 0x04");
    uint8_t stillUnknown[3] = {RESULT_UNCERTAIN, 0x03, ERR_UNCERTAIN};
    check(fdir.reconcile(1, stillUnknown, 3) == ERR_UNCERTAIN, "0x04 is not an answer");
    check(fdir.reconcile(1, RESULT_ON, 4) == ERR_NONE, "someone checked: it was executed");
    checkAnswer(fdir.accept(2, TYPE_TC, OUTPUT_ON, 3), true, 0x00, "new commands are allowed again");
    // The new command must start without the old flag.
    fdir.markProcessing(2);
    fdir.giveUp(2, false);
    uint8_t result[MAX_RESULT];
    uint8_t length;
    fdir.getResult(2, result, length);
    check(result[0] == RESULT_CONFIRMED_FAILURE, "a new ID clears the flag");
}

void testFlagCannotBeSaved(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir fdir(memory, NODE_STM32);
    fdir.provision();
    start(fdir, 1);
    memory.failNextWrite = true;
    check(fdir.markFinalTxPossible(1) == ERR_STORAGE, "flag not saved: do not send the last frame");
}

// ---------------------------------------------------------------- reset counter

void testResetCounter(bool isFlash) {
    FakeMemory memory(isFlash);
    Fdir bench(memory, NODE_NANO);
    bench.provision();
    for (uint32_t i = 1; i <= 300; i++) {
        Fdir restarted(memory, NODE_NANO);
        check(restarted.recordReset() && restarted.counters.resets == i, "one more at every start");
    }
}

void testPowerCutDuringCounter(bool isFlash) {
    int cut = 0;
    bool saved = false;
    while (!saved) {
        FakeMemory memory(isFlash);
        Fdir bench(memory, NODE_NANO);
        bench.provision();
        bench.recordReset();
        bench.recordReset();  // the saved count is now 2

        memory.bytesUntilPowerCut = cut;
        Fdir interrupted(memory, NODE_NANO);
        saved = interrupted.recordReset();
        memory.bytesUntilPowerCut = -1;

        Fdir restarted(memory, NODE_NANO);
        check(restarted.recordReset(), "the counter still works");
        uint32_t resets = restarted.counters.resets;
        if (saved) {
            check(resets == 4, "a saved count is never lost");
        } else {
            check(resets == 3 || resets == 4, "old or new count, never nonsense");
        }
        cut++;
    }
}

// ---------------------------------------------------------------- long random test

// Send IDs 0 to 254, while the power fails at random moments.
void testRandomPowerCuts(bool isFlash) {
    randomState = 4901;  // always the same numbers, so that we can repeat a problem
    int powerCuts = 0;

    for (int session = 0; session < 20; session++) {
        FakeMemory memory(isFlash);
        Fdir* fdir = new Fdir(memory, NODE_NANO);
        fdir->provision();

        for (int id = 0; id <= 254; id++) {
            uint8_t state = randomNumber(2);
            uint8_t command[3] = {0x03, 0x00, state};
            uint8_t result[4] = {0x00, 0x03, 0x00, state};
            bool promised = false;  // did we send ACK_STORED?
            bool done = false;

            for (int attempt = 0; attempt < 200 && !done; attempt++) {
                if (randomNumber(2) == 0) memory.bytesUntilPowerCut = randomNumber(500);

                // Try to do the whole command. Stop at the first thing that fails.
                if (!promised) promised = fdir->accept(id, TYPE_TC, command, 3).ack;
                Record saved;
                if (promised && fdir->retrieve(id, saved) == ERR_NONE) {
                    check(memcmp(saved.payload, command, 3) == 0, "always the right command");
                    if (fdir->markProcessing(id) == ERR_NONE) {
                        done = fdir->complete(id, result, 4) == ERR_NONE;
                    }
                }

                // Is the power gone? Then restart the board.
                if (memory.bytesUntilPowerCut == 0) {
                    powerCuts++;
                    memory.bytesUntilPowerCut = -1;
                    delete fdir;
                    fdir = new Fdir(memory, NODE_NANO);
                    check(fdir->recover() != ACTION_STOP, "a power cut never damages the memory");
                }

                uint8_t savedResult[MAX_RESULT];
                uint8_t length;
                uint8_t error = fdir->getResult(id, savedResult, length);
                if (promised) check(error != ERR_UNKNOWN_ID, "a promised command is never forgotten");
                if (done) check(error == ERR_NONE, "a saved result is never lost");
                if (error == ERR_NONE) {
                    check(length == 4 && memcmp(savedResult, result, 4) == 0, "the right result");
                    done = true;
                }
            }
            check(done, "every command is finished in the end");
        }
        delete fdir;
    }
    printf("    %d commands, %d power cuts\n", 20 * 255, powerCuts);
}

// ---------------------------------------------------------------- run everything

void run(const char* name, void (*test)(bool), bool isFlash) {
    int failedBefore = checksFailed;
    test(isFlash);
    printf("  %s  %s\n", checksFailed == failedBefore ? "ok  " : "FAIL", name);
}

int main() {
    for (int i = 0; i < 2; i++) {
        bool isFlash = (i == 0);
        printf("%s\n", isFlash ? "Fake Flash" : "Fake EEPROM");
        run("CRC and worked example", testCrcAndExample, isFlash);
        run("fake memory behaves correctly", testFakeMemory, isFlash);
        run("save and read back", testSaveAndReadBack, isFlash);
        run("power cut at every byte of a save", testPowerCutDuringSave, isFlash);
        run("flip every bit of a record", testDamagedRecord, isFlash);
        run("driver error", testDriverError, isFlash);
        run("result cannot be saved", testResultCannotBeSaved, isFlash);
        run("not provisioned", testNotProvisioned, isFlash);
        run("first ID is 0", testFirstIdZero, isFlash);
        run("duplicate, conflict and old ID", testDuplicateAndOldIds, isFlash);
        run("last ID", testLastId, isFlash);
        run("busy", testBusy, isFlash);
        run("bad input", testBadInput, isFlash);
        run("provision while busy", testProvisionWhileBusy, isFlash);
        run("result sent twice", testResultSentTwice, isFlash);
        run("restart during PROCESSING, Nano", testRestartNano, isFlash);
        run("the same, not replay-safe", testRestartNotReplaySafe, isFlash);
        run("the same, and 0x04 cannot be saved", testUncertainCannotBeSaved, isFlash);
        run("Nano silent: 0x03 or 0x04", testGiveUp, isFlash);
        run("reconcile after 0x04", testReconcile, isFlash);
        run("final-frame flag cannot be saved", testFlagCannotBeSaved, isFlash);
        run("reset counter", testResetCounter, isFlash);
        run("power cut at every byte of the counter", testPowerCutDuringCounter, isFlash);
        run("many commands with random power cuts", testRandomPowerCuts, isFlash);
    }
    printf("%d checks, %d wrong\n", checksDone, checksFailed);
    return checksFailed == 0 ? 0 : 1;
}
