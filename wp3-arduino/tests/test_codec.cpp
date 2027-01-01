// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Checks Jos's CRC-16 and Hamming code (src/wp2/codec) against Simon's (tests/wp1), on every byte
// and every possible codeword, and on the reference values of the ICD. Two teammates wrote them
// separately, in two languages, so the same mistake in both is unlikely.
// [ICD 3.5 "Extended Hamming (13,8), even parity"]
#include <stdio.h>
#include "../src/wp2/codec.h"
#include "simon_reference.h"  // made by check_with_simon.py from Simon's code

static long checks = 0, different = 0;
static void same(bool ok, const char* what, unsigned value) {
    checks++;
    if (!ok && different++ < 5) printf("FAIL %s differs at 0x%04X\n", what, value);
}

int main() {
    // [ICD 3.5 "29B1"], [ICD 3.6 "DEA2"] and [ICD 3.6 "1484 → 1485 (one bit)"]
    const uint8_t referenceA[7] = {0x01, 0x01, 0x00, 0x03, 0x03, 0x00, 0x01};
    uint8_t b41 = 0;
    same(codec::crc16((const uint8_t*)"123456789", 9) == 0x29B1, "CRC check value", 0x29B1);
    same(codec::crc16(referenceA, 7) == 0xDEA2, "CRC of reference A", 0xDEA2);
    same(codec::hamming_encode(0x41) == 0x1484, "codeword of 41", 0x1484);
    same(codec::hamming_decode(0x1485, b41) == codec::HammingStatus::CORRECTED && b41 == 0x41, "one wrong bit", 0x1485);

    for (unsigned b = 0; b < 256; b++) same(codec::hamming_encode((uint8_t)b) == SIMON_ENCODE[b], "encode", b);

    for (unsigned w = 0; w < 65536; w++) {
        uint8_t byte = 0;
        const codec::HammingStatus status = codec::hamming_decode((uint16_t)w, byte);
        // Simon gives the byte, or nothing (-1). A word that is not the codeword of its byte was repaired.
        const int simon = SIMON_DECODE[w];
        codec::HammingStatus expected = codec::HammingStatus::UNCORRECTABLE;
        if (simon >= 0) expected = SIMON_ENCODE[simon] == w ? codec::HammingStatus::OK : codec::HammingStatus::CORRECTED;
        same(status == expected && (simon < 0 || byte == simon), "decode", w);
    }

    unsigned n = 0;
    for (const SimonMessage& m : SIMON_MESSAGES) {
        uint8_t words[200], back[100];
        const uint8_t length = m.bytes[3];  // TYPE, MSG_ID, LENGTH (2), payload, as in the ICD
        same(codec::crc16(m.bytes, length + 4u) == m.crc, "CRC", n);
        uint16_t corrected = 0;
        codec::hamming_encode_buf(m.bytes + 4, length, words);
        bool equal = codec::hamming_decode_buf(words, length, back, corrected) == codec::HammingStatus::OK && corrected == 0;
        for (uint8_t i = 0; i < length; i++) {
            const uint16_t w = SIMON_ENCODE[m.bytes[4 + i]];
            equal = equal && back[i] == m.bytes[4 + i] && words[2 * i] == w >> 8 && words[2 * i + 1] == (w & 0xFF);
        }
        same(equal, "buffer functions", n++);
    }
    printf("Jos's codec against Simon's: %ld checks, %ld different\n", checks, different);
    return different != 0;
}
