/*
 * can_frame.h: one CAN frame, and functions that build the frames this board sends.
 *
 * Responsibilities
 *   - put values in the byte order of the ICD
 *   - cut a message into segments
 *   - connect to Jos's CRC-16 and Hamming code (codec.h)
 * Not here
 *   - deciding when a frame is sent: tm_sender, tc_receiver, telemetry and uno_node do that
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "icd.h"

// [ICD 3.1 "Classical CAN, 11-bit identifiers"]
struct CanFrame {
    uint16_t id;
    uint8_t  dlc;
    uint8_t  data[icd::MAX_FRAME_SIZE];
};

// ==========================================================
// FRAMES
// ==========================================================

// ACK, NACK, ACK_STORED and TC_RESULT. The order of TC_RESULT differs:
// [ICD 3.3 "the result code is in byte 1 and the SEQ in byte 2"]
CanFrame makeReply(uint16_t id, uint8_t b0, uint8_t b1, uint8_t b2);
CanFrame makeStart(uint16_t id, uint8_t flags, uint8_t msgId, uint8_t length, uint16_t crc);
CanFrame makeData(uint16_t id, uint8_t msgId, uint8_t seq, const uint8_t* payload, uint8_t length);

// The other way round: decodes the codewords of a DATA frame and adds the repaired ones to
// `corrected`. False = a codeword cannot be repaired.
bool readData(const CanFrame& frame, uint8_t* bytes, uint16_t& corrected);

// Has a short frame for this board the size of the ICD? True for all other frames.
bool rightSize(const CanFrame& frame);

// CRC of a complete message.
uint16_t messageCrc(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length);

// ==========================================================
// SEGMENTS
// ==========================================================

// Number of DATA frames for a payload of `length` bytes.
uint8_t frameCount(uint8_t length);
// Number of the last one. The first is 0.
uint8_t lastSegment(uint8_t length);
// Original bytes in segment `seq` of a message of `length` bytes.
uint8_t bytesInSegment(uint8_t length, uint8_t seq);

// ==========================================================
// BYTE ORDER
// ==========================================================

// 2 bytes. For 4 bytes the program uses Lucho's putNumber() in storage.h.
void put16(uint8_t* out, uint16_t value);
