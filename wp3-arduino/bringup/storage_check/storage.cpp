#include "storage.h"
#include <string.h>

uint16_t crc16(const uint8_t* data, uint8_t count) {
    uint16_t crc = 0xFFFF;
    for (uint8_t i = 0; i < count; i++) {
        crc = crc ^ ((uint16_t)data[i] << 8);
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc = crc << 1;
            }
        }
    }
    return crc;
}

void putNumber(uint8_t* box, uint32_t number) {
    box[0] = number >> 24;  // largest part
    box[1] = number >> 16;
    box[2] = number >> 8;
    box[3] = number;        // smallest part
}

uint32_t getNumber(const uint8_t* box) {
    return ((uint32_t)box[0] << 24) | ((uint32_t)box[1] << 16) |
           ((uint32_t)box[2] << 8) | (uint32_t)box[3];
}

// Fills bytes 1 to 133. saveSlot() adds the marker (0) and the CRC (134, 135).
void encode(const Record& record, uint8_t* box) {
    memset(box, 0, RECORD_SIZE);  // unused bytes must be zero
    box[1] = LAYOUT_VERSION;
    putNumber(box + 2, record.generation);
    box[6] = record.id;
    box[7] = record.type;
    box[8] = record.payloadLength;
    box[9] = record.state;
    memcpy(box + 10, record.payload, record.payloadLength);
    box[110] = record.resultLength;
    memcpy(box + 111, record.result, record.resultLength);
    box[133] = record.flags;
}

void decode(const uint8_t* box, Record& record) {
    record.generation = getNumber(box + 2);
    record.id = box[6];
    record.type = box[7];
    record.payloadLength = box[8];
    record.state = box[9];
    memcpy(record.payload, box + 10, MAX_PAYLOAD);
    record.resultLength = box[110];
    memcpy(record.result, box + 111, MAX_RESULT);
    record.flags = box[133];
}

bool saveSlot(Memory& memory, uint8_t slot, uint8_t* box, uint8_t size) {
    // The CRC covers everything except the marker and the CRC itself.
    uint16_t crc = crc16(box + 1, size - 3);
    box[size - 2] = crc >> 8;
    box[size - 1] = crc;

    // Step 1: make the old marker invalid, then prepare (erase) the slot.
    if (!memory.write(slot, 0, &MARKER_INVALID, 1)) return false;
    if (!memory.prepare(slot)) return false;

    // Step 2: write everything except the marker.
    if (!memory.write(slot, 1, box + 1, size - 1)) return false;

    // Step 3: read it back and compare. One byte at a time, to save RAM on the Nano.
    uint8_t check;
    for (uint8_t i = 1; i < size; i++) {
        if (!memory.read(slot, i, &check, 1)) return false;
        if (check != box[i]) return false;
    }

    // Step 4: write the marker last, and read it back.
    bool written = memory.write(slot, 0, &MARKER_COMMITTED, 1);
    bool readBack = memory.read(slot, 0, &check, 1);
    if (written && readBack && check == MARKER_COMMITTED) return true;

    // We will report a failure, so this slot must not count after a restart.
    memory.write(slot, 0, &MARKER_INVALID, 1);
    return false;
}

SlotStatus readSlot(Memory& memory, uint8_t slot, uint8_t* box, uint8_t size) {
    if (!memory.read(slot, 0, box, size)) return SLOT_DAMAGED;
    if (box[0] != MARKER_COMMITTED) return SLOT_NOT_COMMITTED;

    uint16_t savedCrc = ((uint16_t)box[size - 2] << 8) | box[size - 1];
    if (crc16(box + 1, size - 3) != savedCrc) return SLOT_DAMAGED;
    if (box[1] != LAYOUT_VERSION) return SLOT_DAMAGED;
    return SLOT_GOOD;
}
