// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Simulated MCP2515, connected to the simulated SPI bus. It models ONLY what the
// supplied Adafruit library reads and writes, as seen in its source. It was not made
// from the chip's data sheet, so passing these tests does not prove the real chip works.
#pragma once
#include <deque>
#include <string>
#include <vector>
#include "../../src/can_frame.h"

struct SimulatedChip {
    enum Bus { WORKS, REPORTS_ERROR };
    Bus bus = WORKS;
    bool present = true;
    uint8_t csPin = 10;
    uint8_t reg[128] = {0};
    std::vector<CanFrame> sent;       // frames that reached the bus
    std::deque<CanFrame> onBus;       // frames waiting to be received
    std::string serial;               // everything printed to Serial
    unsigned long ms = 0;
    uint8_t pin[32] = {0};

    void deliver();                   // moves waiting frames into free receive buffers
    void select(bool on);
    uint8_t transfer(uint8_t in);

private:
    void store(uint8_t address, uint8_t value);
    void put(int buffer, const CanFrame& f);
    bool selected_ = false;
    std::vector<uint8_t> bytes_;
};
extern SimulatedChip sim;
struct Stopped {};                    // thrown when a sketch waits in delay() for 100 s
