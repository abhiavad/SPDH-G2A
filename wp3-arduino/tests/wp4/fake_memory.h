// Fake memory for the laptop: an array that behaves like Flash or EEPROM.
// It can also misbehave, so that we can test what happens then.
#pragma once
#include <string.h>
#include "memory.h"

struct FakeMemory : Memory {
    bool isFlash;
    uint8_t cells[4][136];
    int bytesUntilPowerCut = -1;  // -1 means: no power cut
    bool failNextRead = false;
    bool failNextWrite = false;
    bool failAllWrites = false;

    FakeMemory(bool flash) {
        isFlash = flash;
        memset(cells, 0xFF, sizeof(cells));  // a new chip is full of 0xFF
    }

    // Changing one byte costs one step. Returns false when the power is gone.
    bool usePower() {
        if (bytesUntilPowerCut == 0) return false;
        if (bytesUntilPowerCut > 0) bytesUntilPowerCut--;
        return true;
    }

    bool read(uint8_t slot, uint8_t offset, uint8_t* data, uint8_t count) override {
        if (bytesUntilPowerCut == 0) return false;
        if (failNextRead) {
            failNextRead = false;
            return false;
        }
        memcpy(data, &cells[slot][offset], count);
        return true;
    }

    bool write(uint8_t slot, uint8_t offset, const uint8_t* data, uint8_t count) override {
        if (failAllWrites) return false;
        if (failNextWrite) {
            failNextWrite = false;
            return false;
        }
        for (int i = 0; i < count; i++) {
            if (!usePower()) return false;
            if (isFlash) {
                // Flash can only change 1-bits into 0-bits.
                cells[slot][offset + i] = cells[slot][offset + i] & data[i];
            } else {
                cells[slot][offset + i] = data[i];
            }
        }
        return true;
    }

    bool prepare(uint8_t slot) override {
        if (!isFlash) return true;
        // Erase from the end to the start. The marker goes last: that is the worst
        // case, because the data is already gone while the marker is still there.
        for (int i = 135; i >= 0; i--) {
            if (!usePower()) return false;
            cells[slot][i] = 0xFF;
        }
        return true;
    }
};
