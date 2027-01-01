// Checks Jos's CRC-16 and Hamming code (src/wp2/codec), which the firmware uses, against our own
// earlier version, on every possible codeword and on the reference values of the ICD.
// [ICD 3.5 "Extended Hamming (13,8), even parity"]
#include <stdio.h>
#include <stdlib.h>
#include "../src/wp2/codec.h"
#include "own_codec.h"

static long checks = 0, different = 0;
static void same(bool ok, const char* what, unsigned value) {
    checks++;
    if (!ok && different++ < 5) printf("FAIL %s differs at 0x%04X\n", what, value);
}

static bool sameStatus(codec::HammingStatus his, HammingResult ours) {
    return (his == codec::HammingStatus::OK) == (ours == HAMMING_OK) &&
           (his == codec::HammingStatus::CORRECTED) == (ours == HAMMING_CORRECTED);
}

int main() {
    // [ICD 3.5 "29B1"], [ICD 3.6 "DEA2"] and [ICD 3.6 "1484 → 1485 (one bit)"]
    const uint8_t referenceA[7] = {0x01, 0x01, 0x00, 0x03, 0x03, 0x00, 0x01};
    uint8_t b41 = 0;
    same(codec::crc16((const uint8_t*)"123456789", 9) == 0x29B1, "CRC check value", 0x29B1);
    same(codec::crc16(referenceA, 7) == 0xDEA2, "CRC of reference A", 0xDEA2);
    same(codec::hamming_encode(0x41) == 0x1484, "codeword of 41", 0x1484);
    same(codec::hamming_decode(0x1485, b41) == codec::HammingStatus::CORRECTED && b41 == 0x41, "one wrong bit", 0x1485);

    for (unsigned b = 0; b < 256; b++) same(codec::hamming_encode((uint8_t)b) == hammingEncode((uint8_t)b), "encode", b);

    for (unsigned w = 0; w < 65536; w++) {
        uint8_t his = 0, ours = 0;
        const codec::HammingStatus s = codec::hamming_decode((uint16_t)w, his);
        const HammingResult r = hammingDecode((uint16_t)w, &ours);
        same(sameStatus(s, r) && (r == HAMMING_REJECTED || his == ours), "decode", w);
    }

    srand(1);
    for (unsigned n = 0; n < 5000; n++) {
        uint8_t message[104], words[200], back[100];
        const uint8_t length = (uint8_t)(1 + rand() % 100);
        for (uint8_t& x : message) x = (uint8_t)rand();
        message[2] = 0;  // TYPE, MSG_ID, LENGTH (2), payload, as in the ICD
        message[3] = length;
        same(codec::crc16(message, length + 4u) == crcOfMessage(message[0], message[1], message + 4, length), "CRC", n);
        uint16_t corrected = 0;
        codec::hamming_encode_buf(message + 4, length, words);
        const bool ok = codec::hamming_decode_buf(words, length, back, corrected) == codec::HammingStatus::OK;
        bool equal = ok && corrected == 0;
        for (uint8_t i = 0; i < length; i++) {
            const uint16_t w = hammingEncode(message[4 + i]);
            equal = equal && back[i] == message[4 + i] && words[2 * i] == w >> 8 && words[2 * i + 1] == (w & 0xFF);
        }
        same(equal, "buffer functions", n);
    }
    printf("Jos's codec tests: %ld checks, %ld different\n", checks, different);
    return different != 0;
}
