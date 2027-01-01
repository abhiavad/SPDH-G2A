// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// The complete program on a computer, with a stand-in for the STM32.
#pragma once
#include "stand_ins.h"
#include "../../src/wp3_abhi/program/uno_node.h"

// The program with a fake CAN bus. Time passes in steps of 1 ms. The STM32 confirms telemetry.
struct Bench {
    FakeCan can; FakeOutput out; FakeLog problems; UnoNode node; uint32_t t = 0;
    bool answerTm = true;
    std::vector<CanFrame> log;  // everything the program sent
    explicit Bench(CommandStore& store) : node(can, store, out, problems) {}

    void run(uint32_t ms) {
        for (uint32_t i = 0; i < ms; i++) {
            node.poll(++t);
            for (const CanFrame& f : can.tx) {
                log.push_back(f);
                if (!answerTm) continue;
                if (f.id == 0x212) { total = f.data[5]; can.rx.push_back(frameOf(0x120, {f.data[1], 0xFF, 0})); }
                if (f.id == 0x213) {
                    can.rx.push_back(frameOf(0x120, {f.data[0], f.data[1], 0}));
                    if (f.data[1] == total - 1) can.rx.push_back(frameOf(0x120, {f.data[0], 0xFE, 0}));
                }
            }
            can.tx.clear();
        }
    }
    void give(CanFrame f, uint32_t ms = 3) { can.rx.push_back(f); run(ms); }
    // Sends a complete message the way the STM32 does.
    void message(uint8_t type, uint8_t id, const Bytes& p) {
        const uint8_t n = (uint8_t)p.size();
        give(makeStart(0x100, type == 7 ? 1 : 3, id, n, messageCrc(type, id, p.data(), n)));
        for (uint8_t s = 0; s < frameCount(n); s++) give(makeData(0x101, id, s, p.data(), n));
    }

private:
    uint8_t total = 0;
};
