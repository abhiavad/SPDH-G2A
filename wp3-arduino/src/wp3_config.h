/*
 * wp3_config.h: every WP3 value or rule that is not fixed by a document.
 *
 * Owns
 *   - hardware values that must be read or measured
 *   - rules that the documents leave open, when they fit in one value or function
 * Not here
 *   - fixed ICD values: icd.h
 *
 * Each entry has a P-number and says what it is, why, who decides and what to change.
 * README.md lists all P-numbers. Rules that need more than one line of code stand next to
 * that code, with their P-number.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include <avr/io.h>
#include <avr/wdt.h>
#include "icd.h"

namespace cfg {

// ==========================================================
// HARDWARE VALUES
// ==========================================================

// [P-01] PROVISIONAL. CAN speed.
// Why: [ICD 3.1 "Classical CAN, 11-bit identifiers, 125 kbit/s"]. The STM32 program uses another
// speed: [STM32 "CAN can_bus_1(PD_0, PD_1, 500000)"]. Both boards must use the same value.
// Library: [LIB Adafruit_MCP2515.cpp "{(long)8E6, (long)125E3, {0x01, 0xb1, 0x05}}"] and
// [LIB Adafruit_MCP2515.cpp "{(long)16E6, (long)125E3, {0x03, 0xf0, 0x86}}"]
// Who decides: Jos and Abhi. To change: this line.
const long CAN_BITRATE_BPS = 125000L;

// [P-02] PLACEHOLDER. Crystal frequency of the MCP2515 module.
// Why: no project document gives it, and a shop page is not proof.
// 0 means "not filled in": CAN then refuses to start. Without this the library would use
// its own value: [LIB Adafruit_MCP2515.h "#define MCP2515_DEFAULT_CLOCK_FREQUENCY 16e6"]
// Who decides: Abhi, by reading the marking on the module.
// To change: write 8000000L or 16000000L in the #define.
#ifndef WP3_CRYSTAL_HZ
#define WP3_CRYSTAL_HZ 0L
#endif
const long MCP2515_CLOCK_HZ = WP3_CRYSTAL_HZ;

// [P-03] PROVISIONAL. Pins for CS and INT of the MCP2515. Nothing is wired yet.
// Why: [DX "CS | D10"] and [DX "INT | D2"]. They do not clash with D4 (output 0) or D13 (SPI
// clock). INT is not used: this program asks the chip for frames in every loop.
// Who decides: Abhi, when wiring. To change: these lines. 0xFF means "not filled in".
#ifndef WP3_CAN_CS_PIN
#define WP3_CAN_CS_PIN 10
#endif
const uint8_t PIN_NOT_SET = 0xFF;
const uint8_t PIN_CAN_CS  = WP3_CAN_CS_PIN;
const uint8_t PIN_CAN_INT = 2;

// [P-04] PROVISIONAL. Pin of output 0.
// Why: [ICD 3.4 "It is connected to Nano pin D4, once we have verified the pin and wiring"]
// Who decides: Abhi, after checking the wiring. To change: this line.
const uint8_t PIN_OUTPUT_0 = 4;

// [P-23] PROVISIONAL. Speed of the text messages over USB. They are not part of any interface.
// Why: own choice, the same number as [ICD 3.1 "115200 baud"] for the ground station.
// Who decides: Abhi. To change: this line and the setting of the Serial Monitor.
const long USB_TEXT_BAUD = 115200L;

// [P-29] PROVISIONAL. 1 = USB test build: the whole program runs without a CAN module, and
// src/usb_partner plays the STM32. 0 = the real program. Both use the same source files.
// Why: [INT "Test storage drivers and recovery independently"], and there is no module yet.
// Who decides: Abhi. To change: this 0 or 1. It must be 0 in the final version.
#ifndef WP3_USB_TEST
#define WP3_USB_TEST 0
#endif

// ==========================================================
// WORK PER LOOP
// ==========================================================

// [P-09] PROVISIONAL. Limits for one pass of the main loop.
// Why: [WP3 "implement bounded main-loop work"]. No file gives numbers: these are own choices.
// Who decides: Abhi, after measuring. To change: these lines.
const uint8_t MAX_RX_PER_LOOP  = 4;
const uint8_t TX_QUEUE_SIZE    = 8;
// Nothing is received while fewer places are free. One frame causes at most two replies (the
// ACK of the last segment and a NACK for the whole message); the third place is spare.
const uint8_t MIN_FREE_PLACES  = 3;
static_assert(TX_QUEUE_SIZE >= MIN_FREE_PLACES, "the queue is smaller than the places it must keep free");

// [P-28] CONFIRMED by a measurement. The board restarts when one loop takes longer than 4 seconds.
// Why: one loop does at most one storage step. The longest step is saving a result, which
// WP4 tries three times [WP4-CODE config.h "const uint8_t SAVE_RESULT_ATTEMPTS = 3;"].
// One try writes 136 bytes and the marker once more: 137 writes of 3.3 ms
// [AVR p.25 "EEPROM write (from CPU) | 26,368 | 3.3ms"] = 0.45 s, so three tries take 1.4 s.
// Measured by Abhi on the real Uno, 1 January 2027: 473 ms for the slowest save, so 1.42 s for
// three, and 395 ms for the longest loop of the USB test.
// 4 s leaves a margin of more than two times. [AVRLIBC avr/wdt.h "#define WDTO_4S     8"]
// Who decides: Abhi. To change: this line. Measure again when Lucho's save function changes.
// WDTO_8S is the longest time that the processor has.
const uint8_t WATCHDOG_TIME = WDTO_4S;

// ==========================================================
// RULES THAT THE DOCUMENTS LEAVE OPEN
// ==========================================================

// [P-05] PLACEHOLDER. Output 0 after a reset, until a command sets it.
// Why: no project document says OFF or "last commanded state". OFF is an own choice.
// Who decides: Lucho, Jos and Abhi. To change: this line for a fixed state. Restoring the
// last state also needs WP4 data.
const uint8_t OUTPUT_AFTER_RESET = icd::OUTPUT_OFF;

// [P-06] PLACEHOLDER. When this board reports degraded or error.
// Why: the ICD gives the values [ICD 3.3 "Health: 00 healthy, 01 degraded, 02 error"] but not
// when to use them. Who decides: the team. To change: this function.
inline uint8_t healthRule(bool storageFault, bool canError, bool peerMissing) {
    if (storageFault) return icd::HEALTH_ERROR;
    if (canError || peerMissing) return icd::HEALTH_DEGRADED;
    return icd::HEALTH_HEALTHY;
}

// [P-07] PROVISIONAL. Which errors raise the faulty message counter.
// Why: the ICD only says [ICD 3.4 "FAULTY_MESSAGE_COUNT | Faulty messages"]. Here: every frame
// or message refused for its content. Who decides: the team, so that both boards count the
// same. To change: this function.
inline bool countsAsFaulty(uint8_t error) {
    switch (error) {
        case icd::ERR_CRC:
        case icd::ERR_HAMMING:
        case icd::ERR_SEQUENCE:
        case icd::ERR_LENGTH:
        case icd::ERR_VERSION:
        case icd::ERR_FLAGS:
        case icd::ERR_COMMAND:
        case icd::ERR_CHARACTER:
        case icd::ERR_PARAMETER:
            return true;
        default:
            return false;
    }
}

// [P-08] PROVISIONAL. After a partial message times out, tell the STM32 with NACK FE 09.
// Why: the ICD lists the code [ICD 3.5 "09 | Message timeout"] but not who sends it.
// Who decides: Jos and Abhi. To change: false = discard without a message.
const bool NACK_ON_MESSAGE_TIMEOUT = true;

// [P-11] PROVISIONAL. CAN_TEC and CAN_REC are read straight from the chip, because the library
// has no public function for them. Written from the data sheet and tried only on the simulated
// chip, so it is NOT TESTED on hardware.
// Why: [DS p.49 "TEC: TRANSMIT ERROR COUNTER REGISTER (ADDRESS: 1Ch)"],
// [DS p.49 "REC: RECEIVE ERROR COUNTER REGISTER (ADDRESS: 1Dh)"] and
// [DS p.67 "Reads data from the register beginning at selected address."] with code 0000 0011.
// Who decides: Abhi, after a test with the module.
// To change: false = always send 0, which is not a measurement.
const bool READ_CAN_ERROR_COUNTERS = true;
const uint8_t MCP2515_READ         = 0x03;
const uint8_t MCP2515_TEC          = 0x1C;
const uint8_t MCP2515_REC          = 0x1D;
// [LIB Adafruit_MCP2515.cpp "new Adafruit_SPIDevice(cspin, 10e6, SPI_BITORDER_MSBFIRST, SPI_MODE0"]
const uint32_t MCP2515_SPI_HZ      = 10000000UL;

}  // namespace cfg

// [P-10] PROVISIONAL. Fault injection: 0 = left out of the program, 1 = a digit from 1 to 6 typed
// in the Serial Monitor switches on one fault, once. The USB test build always has it.
// Why: [WP3 "Provide the receive-side fault injection hook if needed"]. The digits are an own
// choice; fault_hook.cpp lists them. Who decides: Abhi and Jos. To change: this 0 or 1.
#ifndef WP3_FAULT_INJECTION
#define WP3_FAULT_INJECTION WP3_USB_TEST
#endif
