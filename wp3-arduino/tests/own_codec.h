/*
 * own_codec.h: our own CRC-16 and Hamming (13,8), written from the ICD before Jos's was there.
 *
 * TESTS ONLY. The firmware uses Jos's src/wp2/codec. Two versions that were written separately
 * check each other: test_codec.cpp compares them on every possible codeword, and the other
 * tests use this one to play the STM32.
 * Source: [ICD 3.5 "Extended Hamming (13,8), even parity"] and [ICD 3.5 "CRC-16/CCITT-FALSE"]
 */
#pragma once
#include <stdint.h>

// ==========================================================
// CRC-16
// ==========================================================

uint16_t crcUpdate(uint16_t crc, uint8_t byte);
uint16_t crcOf(const uint8_t* data, uint8_t length);
// [ICD 3.5 "TYPE (1), MSG_ID (1), LENGTH (2, high byte first), original decoded payload"]
uint16_t crcOfMessage(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length);

// ==========================================================
// HAMMING
// ==========================================================

enum HammingResult : uint8_t { HAMMING_OK, HAMMING_CORRECTED, HAMMING_REJECTED };

uint16_t hammingEncode(uint8_t byte);
// Writes *byte only when the result is OK or CORRECTED.
HammingResult hammingDecode(uint16_t word, uint8_t* byte);
