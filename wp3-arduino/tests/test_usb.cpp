// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Runs the USB test build of the main sketch on a computer: the same tests as on the Uno,
// with a simulated EEPROM. Then a restart at both places where the sketch can hang.
#include <stdio.h>
#include "simulated_mcp2515.h"
#include <new>
#include "../wp3-arduino.ino"

SimulatedEeprom EEPROM;
int watchdogTime = 0, watchdogFeeds = 0;
static int checks = 0, failures = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool says(const char* text) { return sim.serial.find(text) != std::string::npos; }
static void run(int ms) { const unsigned long end = sim.ms + ms; while (sim.ms < end) { sim.ms++; loop(); } }
static void restart() {
    sim = SimulatedChip();
    sim.ms = 1000;
    new (&can) UsbPartner(); new (&storage) Wp4Store(eeprom); new (&node) UnoNode(can, storage, output);
    setup();
    run(1100);
}

int main(int argc, char**) {
    const bool showText = argc > 1;
    EEPROM.clock = &sim.ms;
    restart();
    CHECK(says("Storage is damaged or not prepared") && watchdogTime == WDTO_4S);
    Serial.typed = "a"; run(5);
    CHECK(says("Upload storage_check"));

    { Fdir bench(eeprom, NODE_NANO); bench.recover(); CHECK(bench.provision()); }
    restart();
    Serial.typed = "a\n"; run(40000);
    CHECK(says("Passed 21 of 21") && !says("FAIL"));
    if (failures || showText) printf("%s", sim.serial.c_str());

    for (const char* letter : {"w", "x"}) {
        Serial.typed = letter;
        bool hung = false;
        try { run(3000); } catch (Stopped&) { hung = true; }
        CHECK(hung);
        const int feeds = watchdogFeeds;
        restart();
        CHECK(feeds > 0 && says("OK    After the restart") && !says("FAIL"));
        Serial.typed = "a"; run(40000);  // and everything still works
        CHECK(says("Passed 21 of 21"));
    }
    CHECK(!EEPROM.outside);
    printf("USB build tests: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
