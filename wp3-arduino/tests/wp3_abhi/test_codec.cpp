// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Checks Jos's CRC-16 and Hamming code (src/wp2_jos) against Simon's (gs/), on every byte and every
// possible codeword. Two teammates wrote them separately, in two languages, so the same mistake in
// both is unlikely. The reference values of the ICD are checked in check_with_simon.py (Simon) and
// codec_check.cpp (Jos).
// [ICD 3.5 "Extended Hamming (13,8), even parity"]
#include <stdio.h>
#include "../../src/wp2_jos/codec.h"
#include "simon_reference.h"  // made by check_with_simon.py from Simon's code

static long checks = 0, different = 0;
static void same(bool ok, const char* what, unsigned value) {
    checks++;
    if (!ok && different++ < 5) printf("FAIL %s differs at 0x%04X\n", what, value);
}

int main() {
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
