// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Runs the real program (WP3_BUILD 0) with the REAL Adafruit library source and Lucho's code,
// against the simulated MCP2515. Compiled a second time with WP3_BUILD 2, it tests the CAN check.
#include "check.h"
#include "simulated_uno/simulated_mcp2515.h"
#include "simulated_uno/simulated_uno.h"
#include "stand_ins.h"
#include <avr/wdt.h>
#include "../../wp3-arduino.ino"

static void powerOn(unsigned long ms = 0) { sim = SimulatedChip(); uno = SimulatedUno(); uno.ms = ms; }
template <class F> static bool stops(F f) { try { f(); } catch (Stopped&) { return true; } return false; }
static void run(int ms) { for (int i = 0; i < ms; i++) { uno.ms++; sim.deliver(); loop(); } }

#if !WP3_CAN_CHECK
static bool wasSent(uint16_t id, Bytes b) { return has(sim.sent, id, b); }

static void testAdapter() {
    powerOn();
    CHECK(can.begin());
    CHECK(sim.reg[0x0F] == 0x00);  // normal mode
    // 125 kbit/s with the 8 MHz crystal of this test, from the library's table
    CHECK(sim.reg[0x2A] == 0x01 && sim.reg[0x29] == 0xB1 && sim.reg[0x28] == 0x05);

    CanFrame f = {0x301, 4, {0, 1, 0, 0x78}};
    CHECK(can.send(f) && sim.sent.size() == 1 && same(sim.sent[0], 0x301, {0, 1, 0, 0x78}));
    CHECK(!can.receive(f));

    sim.onBus.push_back(CanFrame{0x102, 0, {0}});  // STATUS_REQ, no data
    sim.onBus.push_back(CanFrame{0x101, 8, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}});
    sim.deliver();
    CHECK(can.receive(f) && f.id == 0x102 && f.dlc == 0);
    CHECK(can.receive(f) && same(f, 0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}));
    CHECK(!can.receive(f));

    sim.bus = SimulatedChip::REPORTS_ERROR;
    CHECK(!can.send(CanFrame{0x301, 1, {9}}) && can.hasError());
    sim.bus = SimulatedChip::WORKS;
    CHECK(can.send(CanFrame{0x301, 1, {9}}) && !can.hasError());

    sim.reg[0x1C] = 0x60; sim.reg[0x1D] = 0x07;  // error counters, P-11
    CHECK(can.transmitErrors() == 0x60 && can.receiveErrors() == 0x07);

    powerOn();
    sim.present = false;
    CHECK(!can.begin());  // chip does not answer
}

static void testProgram() {
    powerOn(1000);
    setup();
    CHECK(watchdogTime == WDTO_4S);
    run(1100);
    CHECK(watchdogFeeds >= 1100);
    CHECK(wasSent(0x301, {2, 0xFF, 0, 1}));  // heartbeat: "error", because the memory is not prepared
    sim.onBus.push_back(CanFrame{0x100, 8, {1, 1, 3, 0, 3, 1, 0xDE, 0xA2}});
    run(5);
    CHECK(wasSent(0x110, {1, 0xFF, 0}));
    sim.onBus.push_back(CanFrame{0x101, 8, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}});
    run(5);
    CHECK(wasSent(0x110, {1, 0, 0}));
    CHECK(wasSent(0x111, {1, 0xFE, 0x0D}));  // refused: nothing can be saved
    for (auto& f : sim.sent) CHECK(f.id != 0x113 && f.id != 0x112);
    CHECK(uno.pin[4] == 0);
    sim.onBus.push_back(CanFrame{0x102, 0, {0}});
    run(5);
    bool status = false;
    for (auto& f : sim.sent) status = status || f.id == 0x210;
    CHECK(status);                           // STATUS_REQ is not missed
    OutputPin pin(4);
    pin.begin(); pin.set(1); CHECK(uno.pin[4] == 1 && pin.get() == 1);
    pin.set(0); CHECK(uno.pin[4] == 0 && pin.get() == 0);

    // Memory prepared: ICD reference A runs through the main sketch, on simulated EEPROM.
    { UnoEeprom memory; Fdir bench(memory, NODE_NANO); bench.recover(); CHECK(bench.provision()); }
    for (int start = 1; start <= 2; start++) {  // the second time the same ID is a duplicate
        powerOn(1000);
        setup();
        CHECK(uno.serial.empty() && storage.counters().resets == (uint32_t)start);
        CHECK(uno.pin[4] == 0);
        sim.onBus.push_back(CanFrame{0x100, 8, {1, 1, 3, 0, 3, 1, 0xDE, 0xA2}});
        run(5);
        sim.onBus.push_back(CanFrame{0x101, 8, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}});
        run(10);
        CHECK(wasSent(0x113, {1, 0, (uint8_t)(start - 1)}) && wasSent(0x112, {1, 0, 0}));
        CHECK(uno.pin[4] == (start == 1 ? 1 : 0));  // P-05: OFF after a reset
    }

    // A damaged frame through the whole sketch: repaired, and told on the Serial Monitor without waiting.
    CHECK(uno.serial.empty());
    sim.onBus.push_back(CanFrame{0x100, 8, {1, 2, 1, 0, 4, 2, 0x63, 0x89}});
    run(5);
    sim.onBus.push_back(CanFrame{0x101, 8, {2, 0, 0x14, 0x85, 0x13, 0x04, 0x06, 0x18}});
    run(60);
    CHECK(wasSent(0x110, {2, 0, 0}) && uno.serialWaits == 0);
    CHECK(uno.serial.find("Problem in frame: 101 02 00 14 85 13 04 06 18\n"
                          "  Byte 3, bit 0 wrong: 85 must be 84. Data byte: 41\n") == 0);

    powerOn();
    sim.present = false;
    CHECK(stops(setup) && uno.serial.find("CAN start failed") != std::string::npos);
}

int main() {
    testAdapter(); testProgram();
    return report("Real program tests");
}
#else

int main() {
    powerOn();
    setup();
    CHECK(uno.serial.find("OK    Step 1") == 0);
    CHECK(sim.reg[0x0F] == 0x00 && sim.sent.empty());  // normal mode, nothing on the bus
    uno.serial.clear();
    run(5);
    CHECK(uno.serial.empty());
    sim.onBus.push_back(frameOf(0x100, {0x01, 0xAB}));
    run(5);
    CHECK(uno.serial == "> 100 01 AB\n");
    CHECK(EEPROM.writes == 0);                         // the saved command is not touched
    powerOn();
    sim.present = false;
    CHECK(stops(setup) && uno.serial.find("CAN start failed") == 0);
    return report("CAN check tests");
}
#endif
