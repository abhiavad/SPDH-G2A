/*
 * wp3_config.h: the settings of WP3. Every value here can still change.
 *
 * Owns
 *   - which program is built
 *   - hardware values that must be read or measured
 *   - choices that the documents leave open, when they fit in one value
 * Not here
 *   - fixed ICD values: icd.h
 *   - open choices that are a piece of code: they stand in that code, with their P-number
 *
 * Each value says why it is what it is. The table "Open points" in README.md says who decides.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include <avr/io.h>
#include <avr/wdt.h>
#include "icd.h"

// ==========================================================
// WHICH PROGRAM
// ==========================================================

// [P-29] 0 = the real program.
//        1 = the tests over USB. The whole program runs without a CAN module.
//        2 = the check of the CAN module.
// Why: [INT "Test storage drivers and recovery independently"], and there is no module yet.
#ifndef WP3_BUILD
#define WP3_BUILD 0
#endif
#define WP3_USB_TEST  (WP3_BUILD == 1)
#define WP3_CAN_CHECK (WP3_BUILD == 2)

// [P-10] Fault injection: 1 = a digit typed in the Serial Monitor switches on one fault, once.
// 0 = left out of the program. The USB tests always have it.
// Why: [WP3 "Provide the receive-side fault injection hook if needed"].
#ifndef WP3_FAULT_INJECTION
#define WP3_FAULT_INJECTION WP3_USB_TEST
#endif

namespace cfg {

// ==========================================================
// HARDWARE VALUES
// ==========================================================

// [P-01] CAN speed.
// Why: [ICD 3.1 "Classical CAN, 11-bit identifiers, 125 kbit/s"]. The STM32 program uses another
// speed: [STM32 "CAN can_bus_1(PD_0, PD_1, 500000)"]. Both boards must use the same value.
// Library: [LIB Adafruit_MCP2515.cpp "{(long)8E6, (long)125E3, {0x01, 0xb1, 0x05}}"] and
// [LIB Adafruit_MCP2515.cpp "{(long)16E6, (long)125E3, {0x03, 0xf0, 0x86}}"]
const long CAN_BITRATE_BPS = 125000L;

// [P-02] Crystal frequency of the MCP2515 module: 8000000L or 16000000L, read from its marking.
// Why: no project document gives it, and a shop page is not proof.
// 0 means "not filled in": CAN then refuses to start. Without this the library would use
// its own value: [LIB Adafruit_MCP2515.h "#define MCP2515_DEFAULT_CLOCK_FREQUENCY 16e6"]
#ifndef WP3_CRYSTAL_HZ
#define WP3_CRYSTAL_HZ 0L
#endif
const long MCP2515_CLOCK_HZ = WP3_CRYSTAL_HZ;

// [P-03] Pins for CS and INT of the MCP2515. 0xFF means "not filled in".
// Why: [DX "CS | D10"] and [DX "INT | D2"]. They do not clash with D4 (output 0) or D13 (SPI
// clock). INT is not used: this program asks the chip for frames in every loop.
#ifndef WP3_CAN_CS_PIN
#define WP3_CAN_CS_PIN 10
#endif
const uint8_t PIN_NOT_SET = 0xFF;
const uint8_t PIN_CAN_CS  = WP3_CAN_CS_PIN;
const uint8_t PIN_CAN_INT = 2;

// [P-04] Pin of output 0.
// Why: [ICD 3.4 "It is connected to Nano pin D4, once we have verified the pin and wiring"]
const uint8_t PIN_OUTPUT_0 = 4;

// [P-23] Speed of the text messages over USB. They are not part of any interface.
// Why: own choice, the same number as [ICD 3.1 "115200 baud"] for the ground station.
const long USB_TEXT_BAUD = 115200L;

// ==========================================================
// WORK PER LOOP
// ==========================================================

// [P-09] Limits for one pass of the main loop.
// Why: [WP3 "implement bounded main-loop work"]. No file gives numbers: these are own choices.
const uint8_t MAX_RX_PER_LOOP  = 4;
const uint8_t TX_QUEUE_SIZE    = 8;
// Nothing is received while fewer places are free. One frame causes at most two replies (the
// ACK of the last segment and a NACK for the whole message); the third place is spare.
const uint8_t MIN_FREE_PLACES  = 3;
static_assert(TX_QUEUE_SIZE >= MIN_FREE_PLACES, "the queue is smaller than the places it must keep free");

// [P-28] The board restarts when one loop takes longer than 4 seconds.
// Why: one loop does at most one storage step. The longest step is saving a result, which
// WP4 tries three times [WP4-CODE config.h "const uint8_t SAVE_RESULT_ATTEMPTS = 3;"].
// One try writes 136 bytes and the marker once more: 137 writes of 3.3 ms
// [AVR p.25 "EEPROM write (from CPU) | 26,368 | 3.3ms"] = 0.45 s, so three tries take 1.4 s.
// Measured by Abhi on the real Uno, 1 January 2027: 473 ms for the slowest save, so 1.42 s for
// three, and 395 ms for the longest loop of the USB tests.
// 4 s leaves a margin of more than two times. [AVRLIBC avr/wdt.h "#define WDTO_4S     8"]
// Measure again when Lucho's save function changes. WDTO_8S is the longest time there is.
const uint8_t WATCHDOG_TIME = WDTO_4S;

// ==========================================================
// CHOICES THAT THE DOCUMENTS LEAVE OPEN
// ==========================================================

// [P-05] Output 0 after a reset, until a command sets it.
// Why: no project document says OFF or "last commanded state". OFF is an own choice. Restoring the
// last state also needs WP4 data.
const uint8_t OUTPUT_AFTER_RESET = icd::OUTPUT_OFF;

// [P-08] true = after a partial message times out, tell the STM32 with NACK FE 09.
// false = discard it without a message.
// Why: the ICD lists the code [ICD 3.5 "09 | Message timeout"] but not who sends it.
const bool NACK_ON_MESSAGE_TIMEOUT = true;

// [P-11] true = read CAN_TEC and CAN_REC from the chip. false = always send 0, which is not a
// measurement. Why: the library has no public function for them, and our own one in
// can_adafruit.cpp was only tried on the simulated chip.
const bool READ_CAN_ERROR_COUNTERS = true;

}  // namespace cfg
