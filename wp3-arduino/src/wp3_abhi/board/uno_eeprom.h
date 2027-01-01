/*
 * uno_eeprom.h: the three memory functions that WP4 needs, for the EEPROM of the Uno.
 *
 * Responsibilities
 *   - read, write and prepare one slot
 *   - refuse every address outside that slot
 * Not here
 *   - record layout, markers and CRC: Lucho's storage.cpp
 *
 * Owns: EEPROM addresses 0 to 287 [WP4 "Addresses 0–271 for records, 272–287 for the reset counter"].
 *       Nothing else in this program uses the EEPROM.
 * Source: [WP4 "Jos and Abhi only add three small functions: read, write and erase."] and
 *         [WP4-CODE memory.h "Each one returns true if it worked and false if it failed."]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <EEPROM.h>
#include "../../wp4_lucho/config.h"
#include "../../wp4_lucho/memory.h"

class UnoEeprom : public Memory {
public:
    // [WP4-CODE memory.h "Read "count" bytes, starting at byte "offset" of the slot."]
    bool read(uint8_t slot, uint8_t offset, uint8_t* data, uint8_t count) override {
        if (!inside(slot, offset, count)) return false;
        const int address = start(slot) + offset;
        for (uint8_t i = 0; i < count; i++) data[i] = EEPROM.read(address + i);
        return true;
    }

    // [OWN] update() writes only the bytes that change, which saves time and wear
    // [CORE EEPROM.h "return in != *this ? *this = in : *this;"]. Each byte is read back, because
    // the EEPROM functions do not report a failed write.
    bool write(uint8_t slot, uint8_t offset, const uint8_t* data, uint8_t count) override {
        if (!inside(slot, offset, count)) return false;
        const int address = start(slot) + offset;
        for (uint8_t i = 0; i < count; i++) {
            EEPROM.update(address + i, data[i]);
            if (EEPROM.read(address + i) != data[i]) return false;
        }
        return true;
    }

    // [WP4-CODE memory.h "Flash: erase the sector. EEPROM: do nothing."]
    bool prepare(uint8_t slot) override { return slot <= COUNTER_SLOT_B; }

private:
    // [WP4-CODE config.h "EEPROM: slots start at address 0, 136, 272 and 280."]
    static int start(uint8_t slot) {
        if (slot <= RECORD_SLOT_B) return slot * (int)RECORD_SIZE;
        return 2 * (int)RECORD_SIZE + (slot - COUNTER_SLOT_A) * (int)COUNTER_SIZE;
    }

    // [OWN] Safeguard against writing over the next slot.
    static bool inside(uint8_t slot, uint8_t offset, uint8_t count) {
        if (slot > COUNTER_SLOT_B) return false;
        const uint8_t size = slot <= RECORD_SLOT_B ? RECORD_SIZE : COUNTER_SIZE;
        return offset <= size && count <= size - offset;
    }
};
