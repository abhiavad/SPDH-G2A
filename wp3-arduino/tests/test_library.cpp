// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Runs the REAL Adafruit library source against the simulated MCP2515.
#include <stdio.h>
#include "simulated_mcp2515.h"
// Both sketches are compiled here, each in its own namespace.
#include <Adafruit_MCP2515.h>
#include "../src/can_adafruit.h"
#include "../src/uno_node.h"
#include "../src/uno_eeprom.h"
#include "../src/wp4_store.h"
#include "../src/output_pin.h"
namespace program {
#include "../wp3-arduino.ino"
}
namespace check {
#include "../bringup/can_check/can_check.ino"
}

SimulatedEeprom EEPROM;
int watchdogTime = 0, watchdogFeeds = 0;
static int checks = 0, failures = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static bool same(const CanFrame& f, uint16_t id, std::vector<uint8_t> b) {
    return f.id == id && f.dlc == b.size() && memcmp(f.data, b.data(), b.size()) == 0;
}
static bool wasSent(uint16_t id, std::vector<uint8_t> b) {
    for (auto& f : sim.sent) if (same(f, id, b)) return true;
    return false;
}
template <class F> static bool stops(F f) { try { f(); } catch (Stopped&) { return true; } return false; }
static void run(int ms) { for (int i = 0; i < ms; i++) { sim.ms++; sim.deliver(); program::loop(); } }

static void testAdapter() {
    sim = SimulatedChip();
    CHECK(program::can.begin());
    CHECK(sim.reg[0x0F] == 0x00);  // normal mode
    // 125 kbit/s with the 8 MHz crystal of this test, from the library's table
    CHECK(sim.reg[0x2A] == 0x01 && sim.reg[0x29] == 0xB1 && sim.reg[0x28] == 0x05);

    CanFrame f = {0x301, 4, {0, 1, 0, 0x78}};
    CHECK(program::can.send(f) && sim.sent.size() == 1 && same(sim.sent[0], 0x301, {0, 1, 0, 0x78}));
    CHECK(!program::can.receive(f));

    sim.onBus.push_back(CanFrame{0x102, 0, {0}});  // STATUS_REQ, no data
    sim.onBus.push_back(CanFrame{0x101, 8, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}});
    sim.deliver();
    CHECK(program::can.receive(f) && f.id == 0x102 && f.dlc == 0);
    CHECK(program::can.receive(f) && same(f, 0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}));
    CHECK(!program::can.receive(f));

    sim.bus = SimulatedChip::REPORTS_ERROR;
    CHECK(!program::can.send(CanFrame{0x301, 1, {9}}) && program::can.hasError());
    sim.bus = SimulatedChip::WORKS;
    CHECK(program::can.send(CanFrame{0x301, 1, {9}}) && !program::can.hasError());

    sim.reg[0x1C] = 0x60; sim.reg[0x1D] = 0x07;  // error counters, P-11
    CHECK(program::can.transmitErrors() == 0x60 && program::can.receiveErrors() == 0x07);

    sim = SimulatedChip();
    sim.present = false;
    CHECK(!program::can.begin());  // chip does not answer
}

static void testProgram() {
    sim = SimulatedChip();
    sim.ms = 1000;
    program::setup();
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
    CHECK(sim.pin[4] == 0);
    sim.onBus.push_back(CanFrame{0x102, 0, {0}});
    run(5);
    bool status = false;
    for (auto& f : sim.sent) status = status || f.id == 0x210;
    CHECK(status);                           // STATUS_REQ is not missed
    OutputPin pin(4);
    pin.begin(); pin.set(1); CHECK(sim.pin[4] == 1 && pin.get() == 1);
    pin.set(0); CHECK(sim.pin[4] == 0 && pin.get() == 0);

    // Memory prepared: ICD reference A runs through the main sketch, on simulated EEPROM.
    { UnoEeprom memory; Fdir bench(memory, NODE_NANO); bench.recover(); CHECK(bench.provision()); }
    for (int start = 1; start <= 2; start++) {  // the second time the same ID is a duplicate
        sim = SimulatedChip();
        sim.ms = 1000;
        program::setup();
        CHECK(sim.serial.empty() && program::storage.resetCount() == (uint32_t)start);
        CHECK(sim.pin[4] == 0);
        sim.onBus.push_back(CanFrame{0x100, 8, {1, 1, 3, 0, 3, 1, 0xDE, 0xA2}});
        run(5);
        sim.onBus.push_back(CanFrame{0x101, 8, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}});
        run(10);
        CHECK(wasSent(0x113, {1, 0, (uint8_t)(start - 1)}) && wasSent(0x112, {1, 0, 0}));
        CHECK(sim.pin[4] == (start == 1 ? 1 : 0));  // P-05: OFF after a reset
    }

    sim = SimulatedChip();
    sim.present = false;
    CHECK(stops(program::setup) && sim.serial.find("CAN start failed") != std::string::npos);
}

static void testBringUpSketch() {
    sim = SimulatedChip();
    check::setup();
    CHECK(sim.serial == "Step 1 OK: loopback. Now listening to the bus.\n");
    CHECK(sim.reg[0x0F] == 0x00 && sim.sent.empty());
    sim.serial.clear();
    check::loop();
    CHECK(sim.serial.empty());
    sim.onBus.push_back(CanFrame{0x100, 2, {0x01, 0xAB}});
    sim.deliver();
    check::loop();
    CHECK(sim.serial == "id 0x100 data 1 AB\n");
    sim = SimulatedChip();
    sim.present = false;
    CHECK(stops(check::setup) && sim.serial.find("FAIL") == 0);
}

int main() {
    testAdapter(); testProgram(); testBringUpSketch();
    printf("Library tests: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
