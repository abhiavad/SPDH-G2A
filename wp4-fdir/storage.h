// Storage: save bytes so that we can trust them after a power cut.
// This file knows nothing about what a command means.
#pragma once
#include "config.h"
#include "memory.h"

// One complete photo of the current command.
struct Record {
    uint32_t generation;
    uint8_t id;
    uint8_t type;
    uint8_t payloadLength;
    uint8_t state;
    uint8_t payload[MAX_PAYLOAD];
    uint8_t resultLength;
    uint8_t result[MAX_RESULT];
    uint8_t flags;
};

// What we can find when we read a slot.
enum SlotStatus {
    SLOT_NOT_COMMITTED,  // no marker: ignore this slot
    SLOT_GOOD,           // marker and CRC are correct
    SLOT_DAMAGED         // marker is there but the CRC is wrong, or reading failed
};

// CRC-16/CCITT-FALSE, the same one as in the ICD.
uint16_t crc16(const uint8_t* data, uint8_t count);

// Split a number into 4 bytes (high byte first), and put it together again.
void putNumber(uint8_t* box, uint32_t number);
uint32_t getNumber(const uint8_t* box);

// Record -> 136 bytes, and 136 bytes -> Record.
void encode(const Record& record, uint8_t* box);
void decode(const uint8_t* box, Record& record);

// Safe save. Fills in the CRC, and writes the marker last.
bool saveSlot(Memory& memory, uint8_t slot, uint8_t* box, uint8_t size);

// Read a slot and check it.
SlotStatus readSlot(Memory& memory, uint8_t slot, uint8_t* box, uint8_t size);
