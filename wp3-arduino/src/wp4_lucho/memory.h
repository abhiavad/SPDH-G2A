// The three functions Jos (Flash) and Abhi (EEPROM) write for their board.
// Each one returns true if it worked and false if it failed.
#pragma once
#include <stdint.h>

struct Memory {
    // Read "count" bytes, starting at byte "offset" of the slot.
    virtual bool read(uint8_t slot, uint8_t offset, uint8_t* data, uint8_t count) = 0;

    // Write "count" bytes, starting at byte "offset" of the slot.
    virtual bool write(uint8_t slot, uint8_t offset, const uint8_t* data, uint8_t count) = 0;

    // Make the slot ready for new data. Flash: erase the sector. EEPROM: do nothing.
    virtual bool prepare(uint8_t slot) = 0;
};
