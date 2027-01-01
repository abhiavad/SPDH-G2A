// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// First check on the Arduino Uno R3 [D-01] (WP3 task 3). Needs only the Uno and its USB cable.
// It runs Jos's Hamming and CRC-16 code, which the Uno program uses, on the real processor and
// compares the results with the reference values in ICD v1.0, sections 3.5 and 3.6.
//
// codec.*, can_frame.* and icd.h in this folder are copies of the files in src/.
// tests/run_tests.sh checks that they are identical.

#include "can_frame.h"
#include "codec.h"
#include "icd.h"

using codec::HammingStatus;

static int passed = 0;
static int failed = 0;

static void report(const __FlashStringHelper* name, bool ok) {
  Serial.print(ok ? F("OK    ") : F("FAIL  "));
  Serial.println(name);
  if (ok) passed++; else failed++;
}

// [ICD 3.5 "29B1"]
static bool crcTest() {
  return codec::crc16((const uint8_t*)"123456789", 9) == 0x29B1;
}

// [ICD 3.5 "0F77"], the table of example codewords
static bool codewordTest() {
  return codec::hamming_encode(0x00) == 0x0000 && codec::hamming_encode(0x01) == 0x1007 &&
         codec::hamming_encode(0x03) == 0x001E && codec::hamming_encode(0x41) == 0x1484 &&
         codec::hamming_encode(0xFF) == 0x0F77;
}

// [ICD 3.6 "1484 → 1485 (one bit)"]
static bool oneBitTest() {
  uint8_t b = 0;
  return codec::hamming_decode(0x1485, b) == HammingStatus::CORRECTED && b == 0x41;
}

// [ICD 3.6 "1487"]
static bool twoBitTest() {
  uint8_t b = 0;
  return codec::hamming_decode(0x1487, b) == HammingStatus::UNCORRECTABLE;
}

// All 256 bytes, each with every single and every double bit error.
static bool allErrorsTest() {
  for (int v = 0; v < 256; v++) {
    const uint16_t word = codec::hamming_encode((uint8_t)v);
    uint8_t b = 0;
    if (codec::hamming_decode(word, b) != HammingStatus::OK || b != v) return false;
    for (uint8_t i = 0; i < 13; i++) {
      const uint16_t one = word ^ ((uint16_t)1 << i);
      if (codec::hamming_decode(one, b) != HammingStatus::CORRECTED || b != v) return false;
      for (uint8_t j = i + 1; j < 13; j++) {
        if (codec::hamming_decode(one ^ ((uint16_t)1 << j), b) != HammingStatus::UNCORRECTABLE) return false;
      }
    }
  }
  return true;
}

static bool sameData(const CanFrame& f, const uint8_t* expected, uint8_t length) {
  return f.dlc == length && memcmp(f.data, expected, length) == 0;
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
  const uint8_t last[4] = {0x03, 0x21, 0x13, 0x4F};
  const uint16_t crc = messageCrc(icd::TYPE_TEST_DATA, 3, text, 100);
  return codec::crc16(text, 100) == 0xE331 &&
         sameData(makeStart(icd::ID_TC_START, icd::FLAGS_DATA, 3, 100, crc), start, 8) &&
         sameData(makeData(icd::ID_TC_DATA, 3, 33, text, 100), last, 4);
}

void setup() {
  Serial.begin(115200);
  while (!Serial) delay(10);
  Serial.println();
  Serial.println(F("WP3 Uno check 2.0"));
  report(F("1 CRC-16 check value 29B1"), crcTest());
  report(F("2 Five Hamming reference codewords"), codewordTest());
  report(F("3 One wrong bit: 1485 corrected to 41"), oneBitTest());
  report(F("4 Two wrong bits: 1487 rejected"), twoBitTest());
  report(F("5 All bytes, all one-bit and two-bit errors"), allErrorsTest());
  report(F("6 SET_OUTPUT frames, ICD reference A"), setOutputTest());
  report(F("7 100-character frames, ICD reference B"), longTextTest());
  Serial.print(F("Passed "));
  Serial.print(passed);
  Serial.print(F(" of "));
  Serial.println(passed + failed);
}

void loop() {}
