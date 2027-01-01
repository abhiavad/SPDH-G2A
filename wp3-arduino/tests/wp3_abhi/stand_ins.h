// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Stand-ins for the CAN bus, the output pin and the STM32, for the tests on a computer.
#pragma once
#include <string.h>
#include <deque>
#include <vector>
#include "../../src/wp3_abhi/program/uno_node.h"

typedef std::vector<uint8_t> Bytes;

static inline CanFrame frameOf(uint16_t id, Bytes b) {
    CanFrame f = {id, (uint8_t)b.size(), {0, 0, 0, 0, 0, 0, 0, 0}};
    for (size_t i = 0; i < b.size(); i++) f.data[i] = b[i];
    return f;
}
static inline bool same(const CanFrame& f, uint16_t id, Bytes b) {
    return f.id == id && f.dlc == b.size() && memcmp(f.data, b.data(), b.size()) == 0;
}
static inline int count(const std::vector<CanFrame>& v, uint16_t id) { int n = 0; for (auto& f : v) n += f.id == id; return n; }
static inline bool has(const std::vector<CanFrame>& v, uint16_t id, Bytes b) { for (auto& f : v) if (same(f, id, b)) return true; return false; }

struct FakeCan : CanPort {
    std::deque<CanFrame> rx;    // on their way to the program
    std::vector<CanFrame> tx;   // sent by the program
    bool blocked = false, error = false;
    bool receive(CanFrame& f) override { if (rx.empty()) return false; f = rx.front(); rx.pop_front(); return true; }
    bool send(const CanFrame& f) override { if (blocked) return false; tx.push_back(f); return true; }
    uint8_t transmitErrors() override { return 0; }
    uint8_t receiveErrors() override { return 0; }
    bool hasError() override { return error; }
};

struct FakeOutput : OutputPort {
    uint8_t state = 9; int calls = 0; bool works = true;
    bool set(uint8_t s) override { calls++; if (!works) return false; state = s; return true; }
    uint8_t get() override { return state; }
};

// The program with a fake CAN bus. Time passes in steps of 1 ms. The STM32 confirms telemetry.
struct Bench {
    FakeCan can; FakeOutput out; UnoNode node; uint32_t t = 0;
    bool answerTm = true;
    std::vector<CanFrame> log;  // everything the program sent
    explicit Bench(CommandStore& store) : node(can, store, out) {}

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
