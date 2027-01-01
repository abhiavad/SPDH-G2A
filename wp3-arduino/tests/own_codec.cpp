#include "own_codec.h"

namespace icd {  // [ICD 3.5 "polynomial 0x1021, initial value 0xFFFF, no reflection, final XOR 0"]
const uint16_t CRC_POLYNOMIAL = 0x1021;
const uint16_t CRC_INIT = 0xFFFF;
const uint8_t DATA_BITS = 8;
const uint8_t LAST_CHECKED_POSITION = 12;  // [ICD 3.5 "all positions from 1 to 12"]
const uint8_t OVERALL_POSITION = 13;       // [ICD 3.5 "Overall check bit | Position 13"]
const uint16_t UNUSED_BITS = 0xE000;       // [ICD 3.5 "bits 13–15 are zero"]
}

// ==========================================================
// CRC-16
// ==========================================================

// One byte, highest bit first. [ICD 3.5 "polynomial 0x1021, initial value 0xFFFF, no reflection"]
uint16_t crcUpdate(uint16_t crc, uint8_t byte) {
    crc ^= (uint16_t)byte << 8;
    for (uint8_t i = 0; i < 8; i++) {
        crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ icd::CRC_POLYNOMIAL) : (uint16_t)(crc << 1);
    }
    return crc;
}

// CRC of a text alone. [ICD 3.6 "F88A is the CRC of the text alone. It is returned in the result."]
uint16_t crcOf(const uint8_t* data, uint8_t length) {
    uint16_t crc = icd::CRC_INIT;
    for (uint8_t i = 0; i < length; i++) crc = crcUpdate(crc, data[i]);
    return crc;
}

// [ICD 3.5 "TYPE (1), MSG_ID (1), LENGTH (2, high byte first), original decoded payload"]
uint16_t crcOfMessage(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length) {
    uint16_t crc = crcUpdate(icd::CRC_INIT, type);
    crc = crcUpdate(crc, msgId);
    crc = crcUpdate(crc, 0);  // high byte of LENGTH; [ICD 3.1 "100 original bytes per message"]
    crc = crcUpdate(crc, length);
    for (uint8_t i = 0; i < length; i++) crc = crcUpdate(crc, payload[i]);
    return crc;
}

// ==========================================================
// HAMMING
// ==========================================================

// [ICD 3.5 "Positions 3, 5, 6, 7, 9, 10, 11, 12, starting with original bit 0"]
static const uint8_t DATA_POSITION[icd::DATA_BITS] = {3, 5, 6, 7, 9, 10, 11, 12};

// [ICD 3.5 "Position 1 is bit 0 of a 16-bit word"]
static uint16_t bitAt(uint8_t position) { return (uint16_t)1 << (position - 1); }

// Syndrome S. [ICD 3.5 "combine the numbers of all positions from 1 to 12 that contain a 1, using XOR"]
static uint8_t syndromeOf(uint16_t word) {
    uint8_t syndrome = 0;
    for (uint8_t position = 1; position <= icd::LAST_CHECKED_POSITION; position++) {
        if (word & bitAt(position)) syndrome ^= position;
    }
    return syndrome;
}

// Overall parity P. [ICD 3.5 "0 if the total number of 1s in the 13 bits is even, 1 if it is odd"]
static bool isOdd(uint16_t word) {
    bool odd = false;
    for (uint8_t position = 1; position <= icd::OVERALL_POSITION; position++) {
        if (word & bitAt(position)) odd = !odd;
    }
    return odd;
}

// [ICD 3.5 "Extended Hamming (13,8), even parity"]
uint16_t hammingEncode(uint8_t byte) {
    uint16_t word = 0;
    for (uint8_t i = 0; i < icd::DATA_BITS; i++) {
        if (byte & (1 << i)) word |= bitAt(DATA_POSITION[i]);
    }

    // [ICD 3.5 "Hamming check bits | Positions 1, 2, 4, 8"]. Setting them to the bits of S
    // makes the new S zero, which is even parity in every group.
    const uint8_t syndrome = syndromeOf(word);
    for (uint8_t check = 1; check <= 8; check <<= 1) {
        if (syndrome & check) word |= bitAt(check);
    }

    // [ICD 3.5 "13 | All positions, 1 to 13"]
    if (isOdd(word)) word |= bitAt(icd::OVERALL_POSITION);
    return word;
}

// The five rows of the table in ICD 3.5, "Hamming decoding".
HammingResult hammingDecode(uint16_t word, uint8_t* byte) {
    // [ICD 3.5 "Also reject a codeword whose three unused bits are not zero."]
    if (word & icd::UNUSED_BITS) return HAMMING_REJECTED;

    const uint8_t syndrome = syndromeOf(word);
    const bool odd = isOdd(word);
    HammingResult result = HAMMING_OK;  // [ICD 3.5 "0 | 0 | No error | Accept"]

    if (odd) {
        // [ICD 3.5 "13–15 | 1 | Impossible position | Reject"]
        if (syndrome > icd::LAST_CHECKED_POSITION) return HAMMING_REJECTED;
        // [ICD 3.5 "0 | 1 | Only the overall check bit (13) is wrong"], otherwise
        // [ICD 3.5 "1–12 | 1 | One wrong bit, at position S"]
        const uint8_t wrong = (syndrome == 0) ? icd::OVERALL_POSITION : syndrome;
        word ^= bitAt(wrong);
        result = HAMMING_CORRECTED;
    } else if (syndrome != 0) {
        return HAMMING_REJECTED;  // [ICD 3.5 "Not 0 | 0 | Two wrong bits | Reject"]
    }

    uint8_t decoded = 0;
    for (uint8_t i = 0; i < icd::DATA_BITS; i++) {
        if (word & bitAt(DATA_POSITION[i])) decoded |= 1 << i;
    }
    *byte = decoded;
    return result;
}
