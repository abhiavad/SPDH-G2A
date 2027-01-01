// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Runs the USB tests (WP3_BUILD 1) on a computer: the same letters as on the Uno, with a simulated
// EEPROM. Then a restart at every place where the sketch can hang.
#include "check.h"
#include <avr/wdt.h>
#include <new>
#include "simulated_uno/simulated_uno.h"
#include "../../wp3-arduino.ino"

static bool says(const char* text) { return uno.serial.find(text) != std::string::npos; }
static void run(int ms) { const unsigned long end = uno.ms + ms; while (uno.ms < end) { uno.ms++; loop(); } }
static void restart() {
    uno = SimulatedUno();
    uno.ms = 1000;
    new (&can) UsbTests(); new (&storage) Wp4Store(eeprom); new (&monitor) SerialMonitor(); new (&node) UnoNode(can, storage, output, monitor);
    setup();
    run(1100);
}

// Types a letter that must end in a restart.
static void typeAndRestart(const char* letter) {
    Serial.typed = letter;
    bool hung = false;
    try { run(3000); } catch (Stopped&) { hung = true; }
    CHECK(hung && watchdogFeeds > 0);
}

int main(int argc, char**) {
    EEPROM.clock = &uno.ms;
    restart();
    CHECK(says("Storage is damaged or not prepared") && watchdogTime == WDTO_4S);
    Serial.typed = "a"; run(5);
    CHECK(says("Storage is not prepared. Type p."));
    Serial.typed = "s"; run(5);
    CHECK(says("Bytes in use for storage: 0\n") && says("State: not prepared"));
    Serial.typed = "c"; run(5);
    CHECK(says("Passed 7 of 7") && !says("FAIL"));

    for (const char* letter : {"p", "t"}) {
        typeAndRestart(letter);
        CHECK(says("OK    memory prepared") && !says("FAIL"));
        if (*letter == 't') CHECK(says("Passed\n"));
        restart();
        CHECK(!says("damaged") && storage.counters().resets == 1);
    }

    Serial.typed = "a\n"; run(40000);
    CHECK(says("Passed 23 of 23") && !says("FAIL"));
    if (failures || argc > 1) printf("%s", uno.serial.c_str());
    Serial.typed = "t"; run(5);
    CHECK(says("Nothing was changed"));

    for (const char* letter : {"w", "x"}) {
        typeAndRestart(letter);
        restart();
        CHECK(says("OK    After the restart") && !says("FAIL"));
        Serial.typed = "a"; run(40000);  // and everything still works
        CHECK(says("Passed 23 of 23"));
    }
    CHECK(!EEPROM.outside);
    return report("USB tests");
}
