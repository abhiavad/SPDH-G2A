// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "codec_check.h"
#include <string.h>
#include "../../wp2_jos/codec.h"
#include "../board/watchdog.h"
#include "../program/can_frame.h"
#include "usb_text.h"

using codec::HammingStatus;

// ==========================================================
// JOS'S CODE
// ==========================================================

// [ICD 3.5 "29B1"]
static bool crcTest() { return codec::crc16((const uint8_t*)"123456789", 9) == 0x29B1; }

// [ICD 3.5 "0F77"], the table of example codewords
static bool codewordTest() {
    return codec::hamming_encode(0x00) == 0x0000 && codec::hamming_encode(0x01) == 0x1007 &&
           codec::hamming_encode(0x03) == 0x001E && codec::hamming_encode(0x41) == 0x1484 &&
           codec::hamming_encode(0xFF) == 0x0F77;
}

// [ICD 3.6 "1484 → 1485 (one bit)"]
static bool oneBitTest() {
    uint8_t byte = 0;
    return codec::hamming_decode(0x1485, byte) == HammingStatus::CORRECTED && byte == 0x41;
}

// [ICD 3.6 "1487"]
static bool twoBitTest() {
    uint8_t byte = 0;
    return codec::hamming_decode(0x1487, byte) == HammingStatus::UNCORRECTABLE;
}

static bool allErrorsTest() {
    for (int v = 0; v < 256; v++) {
        feedWatchdog();  // all bytes together take about 2 s on the Uno
        const uint16_t word = codec::hamming_encode((uint8_t)v);
        uint8_t byte = 0;
        if (codec::hamming_decode(word, byte) != HammingStatus::OK || byte != v) return false;
        for (uint8_t i = 0; i < 13; i++) {
            const uint16_t one = word ^ ((uint16_t)1 << i);
            if (codec::hamming_decode(one, byte) != HammingStatus::CORRECTED || byte != v) return false;
            for (uint8_t j = i + 1; j < 13; j++) {
                const uint16_t two = one ^ ((uint16_t)1 << j);
                if (codec::hamming_decode(two, byte) != HammingStatus::UNCORRECTABLE) return false;
            }
        }
    }
    return true;
}

// ==========================================================
// OUR FRAMES
// ==========================================================

static bool sameData(const CanFrame& frame, const uint8_t* expected, uint8_t length) {
    return frame.dlc == length && memcmp(frame.data, expected, length) == 0;
}

// Reference A: SET_OUTPUT, ID 01, output 0 ON. [ICD 3.6 "DEA2"]
static bool setOutputTest() {
    const uint8_t command[3] = {0x03, 0x00, 0x01};
    const uint8_t start[8] = {0x01, 0x01, 0x03, 0x00, 0x03, 0x01, 0xDE, 0xA2};
    const uint8_t data[8] = {0x01, 0x00, 0x00, 0x1E, 0x00, 0x00, 0x10, 0x07};
    const uint16_t crc = messageCrc(icd::TYPE_TC, 1, command, 3);
    return sameData(makeStart(icd::ID_TC_START, icd::FLAGS_COMMAND, 1, 3, crc), start, 8) &&
           sameData(makeData(icd::ID_TC_DATA, 1, 0, command, 3), data, 8);
}

// Reference B: 0123456789 ten times, ID 03. [ICD 3.6 "E331"]
static bool longTextTest() {
    uint8_t text[100];
    for (uint8_t i = 0; i < 100; i++) text[i] = '0' + i % 10;
    const uint8_t start[8] = {0x01, 0x03, 0x01, 0x00, 0x64, 0x22, 0x5B, 0x61};
    const uint8_t first[8] = {0x03, 0x00, 0x03, 0x03, 0x13, 0x04, 0x13, 0x1A};
    const uint8_t last[4] = {0x03, 0x21, 0x13, 0x4F};
    const uint16_t crc = messageCrc(icd::TYPE_TEST_DATA, 3, text, 100);
    return codec::crc16(text, 100) == 0xE331 &&
           sameData(makeStart(icd::ID_TC_START, icd::FLAGS_DATA, 3, 100, crc), start, 8) &&
           sameData(makeData(icd::ID_TC_DATA, 3, 0, text, 100), first, 8) &&
           sameData(makeData(icd::ID_TC_DATA, 3, 33, text, 100), last, 4);
}

// ==========================================================
// ALL
// ==========================================================

static uint8_t passed;

static void test(const __FlashStringHelper* name, bool ok) {
    printResult(name, ok);
    if (ok) passed++;
}

void checkCodec() {
    passed = 0;
    test(F("CRC-16 check value 29B1"), crcTest());
    test(F("Five Hamming reference codewords"), codewordTest());
    test(F("One wrong bit: 1485 corrected to 41"), oneBitTest());
    test(F("Two wrong bits: 1487 rejected"), twoBitTest());
    test(F("All bytes, all one-bit and two-bit errors"), allErrorsTest());
    test(F("SET_OUTPUT frames, ICD reference A"), setOutputTest());
    test(F("100-character frames, ICD reference B"), longTextTest());
    printTotal(passed, 7);
}
