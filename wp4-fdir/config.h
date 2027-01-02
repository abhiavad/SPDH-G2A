// All the numbers we agreed on, in one place.
// If a decision changes, only this file should change.
#pragma once
#include <stdint.h>

// --- Slots -------------------------------------------------------------
// Slots 0 and 1 hold the command record. Slots 2 and 3 hold the reset counter.
// Flash:  each slot is its own sector.
// EEPROM: slots start at address 0, 136, 272 and 280.
const uint8_t RECORD_SLOT_A = 0;
const uint8_t RECORD_SLOT_B = 1;
const uint8_t COUNTER_SLOT_A = 2;
const uint8_t COUNTER_SLOT_B = 3;

// --- Sizes in bytes ----------------------------------------------------
const uint8_t RECORD_SIZE = 136;
const uint8_t COUNTER_SIZE = 8;
const uint8_t MAX_PAYLOAD = 100;
const uint8_t MAX_RESULT = 22;

// --- Commit marker (byte 0 of every slot) --------------------------------
const uint8_t MARKER_COMMITTED = 0xA5;
const uint8_t MARKER_INVALID = 0x00;

const uint8_t LAYOUT_VERSION = 0x01;

// --- States --------------------------------------------------------------
const uint8_t STATE_EMPTY = 0x00;
const uint8_t STATE_STORED = 0x01;
const uint8_t STATE_PROCESSING = 0x02;
const uint8_t STATE_COMPLETED = 0x03;
const uint8_t STATE_FAILED = 0x04;

// --- Recovery flag (STM32 only) --------------------------------------------
const uint8_t FLAG_FINAL_FRAME_MAYBE_SENT = 0x01;

// --- Packet types (ICD 3.2) ---------------------------------------------------
const uint8_t TYPE_TC = 0x01;
const uint8_t TYPE_TEST_DATA = 0x07;

// Commands have ID 0x00 to 0xFE. 0xFF means: no command (ICD 3.2).
const uint8_t NO_ID = 0xFF;

// --- Error codes (ICD 3.5) -------------------------------------------------------
const uint8_t ERR_NONE = 0x00;
const uint8_t ERR_INVALID_LENGTH = 0x04;
const uint8_t ERR_INVALID_COMMAND = 0x06;
const uint8_t ERR_BUSY = 0x07;
const uint8_t ERR_LINK_TIMEOUT = 0x0B;
const uint8_t ERR_STORAGE = 0x0D;
const uint8_t ERR_ID_CONFLICT = 0x13;
const uint8_t ERR_UNCERTAIN = 0x14;
const uint8_t ERR_UNKNOWN_ID = 0x16;

// --- Result codes (ICD 3.4), first byte of a result --------------------------------
const uint8_t RESULT_SUCCESS = 0x00;
const uint8_t RESULT_CONFIRMED_FAILURE = 0x03;
const uint8_t RESULT_UNCERTAIN = 0x04;

// If saving a result fails, try this many times in total.
const uint8_t SAVE_RESULT_ATTEMPTS = 3;
