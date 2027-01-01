// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Short ways to write and compare CAN frames in the tests.
#pragma once
#include <string.h>
#include <vector>
#include "../../src/wp3_abhi/program/can_frame.h"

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
