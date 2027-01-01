// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "storage_check.h"
#include "../board/watchdog.h"
#include "usb_text.h"

void showStorage(Memory& memory) {
    uint16_t used = 0;
    for (uint8_t slot = RECORD_SLOT_A; slot <= COUNTER_SLOT_B; slot++) {
        uint8_t byte;
        for (uint8_t i = 0; memory.read(slot, i, &byte, 1); i++) if (byte != 0xFF) used++;
    }
    printNumber(F("Bytes in use for storage: "), used);
    Fdir fdir(memory, NODE_NANO);
    switch (fdir.recover()) {
        case ACTION_STOP: Serial.println(F("State: not prepared, or damaged")); break;
        case ACTION_WAIT: Serial.println(F("State: ready, no command saved")); break;
        case ACTION_REPORT_RESULT: Serial.println(F("State: ready, last command finished")); break;
        default: Serial.println(F("State: a command is not finished. p will be refused")); break;
    }
}

static bool prepare(Fdir& fdir) {
    fdir.recover();  // needed first: otherwise an unfinished command is not noticed
    return fdir.provision();
}

void prepareStorage(Memory& memory) {
    Fdir fdir(memory, NODE_NANO);
    printResult(F("memory prepared"), prepare(fdir));
}

static bool timed(const __FlashStringHelper* name, bool ok, unsigned long start) {
    const unsigned long ms = millis() - start;
    printResult(name, ok);
    printNumber(F("      ms: "), (long)ms);
    feedWatchdog();
    return ok;
}

bool timeStorage(Memory& memory) {
    Fdir fdir(memory, NODE_NANO);
    if (fdir.recover() != ACTION_WAIT) {
        Serial.println(F("First type p. Nothing was changed."));
        return false;
    }
    uint8_t text[MAX_PAYLOAD];
    for (uint8_t i = 0; i < MAX_PAYLOAD; i++) text[i] = '0' + i % 10;
    const uint8_t result[6] = {RESULT_SUCCESS, 0, 0, 100, 0, 0};

    unsigned long start = millis();
    bool ok = fdir.accept(1, TYPE_TEST_DATA, text, MAX_PAYLOAD).ack;
    bool all = timed(F("save the command"), ok, start);
    start = millis();
    ok = fdir.markProcessing(1) == ERR_NONE;
    all = timed(F("save 'started'"), ok, start) && all;
    start = millis();
    ok = fdir.complete(1, result, sizeof(result)) == ERR_NONE;
    all = timed(F("save the result"), ok, start) && all;

    ok = fdir.recover() == ACTION_REPORT_RESULT;
    printResult(F("read back"), ok);
    all = all && ok;
    ok = prepare(fdir);
    printResult(F("memory prepared again"), ok);
    Serial.println(all && ok ? F("Passed") : F("NOT passed"));
    return true;
}
