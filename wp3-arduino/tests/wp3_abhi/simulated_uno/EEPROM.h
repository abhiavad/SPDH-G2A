// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// TEST STAND-IN for the Arduino EEPROM library: 1024 bytes, FF when new.
#pragma once
#include <stdint.h>
#include <string.h>
struct SimulatedEeprom {
    uint8_t cell[1024];
    int  writes = 0;
    int  brokenCell = -1;  // this cell never changes
    unsigned long* clock = 0;  // if set: every written byte takes 3.4 ms, as on the real board
    bool outside = false;  // an address outside 0-287 was used
    SimulatedEeprom() { memset(cell, 0xFF, sizeof(cell)); }
    uint8_t read(int a) { outside = outside || a < 0 || a > 287; return cell[a & 1023]; }
    void update(int a, uint8_t v) {
        if (read(a) == v || a == brokenCell) return;
        cell[a & 1023] = v;
        writes++;
        if (clock && writes % 5 == 0) *clock += 17;
    }
};
extern SimulatedEeprom EEPROM;
