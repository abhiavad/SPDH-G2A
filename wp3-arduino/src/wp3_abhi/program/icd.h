/*
 * icd.h: every fixed value from the Software ICD v1.0.
 *
 * Owns
 *   - values that both boards must share. Change them only if the ICD changes.
 * Not here
 *   - values that are still open: wp3_config.h
 *   - Hamming and CRC-16: Jos's codec.h
 *   - a number that Lucho's config.h already has. "using ::NAME;" takes it from there, so that it
 *     is written down once. If he renames one, only this file has to change
 *
 * Each citation gives the ICD section and a text that stands there word for word.
 * SOURCES.md explains the notation.
 *
 * ICD v1.0 calls this board "Nano", because the team planned one. It is now an Uno R3 [D-01].
 * Names that come from the ICD keep that word.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "../../wp4_lucho/config.h"

namespace icd {

// ==========================================================
// TIMING AND RETRIES
// ==========================================================

// [ICD 3.1 "ACK for one segment | 250 ms"]
const uint16_t SEGMENT_ACK_MS         = 250;
// [ICD 3.1 "ACK_STORED, or the final TM_ACK for a complete result | 2 s"]
const uint16_t MESSAGE_ACK_MS         = 2000;
// [ICD 3.1 "The rest of a partly received message | 2 s without new data"]
const uint16_t RECEIVE_TIMEOUT_MS     = 2000;
// [ICD 3.1 "Heartbeat from the other board | 3 s | Report a missing heartbeat"]
const uint16_t PEER_HEARTBEAT_MS      = 3000;
// [ICD 3.1 "4 in total, which is the first transmission plus 3 retries"]
const uint8_t  MAX_ATTEMPTS           = 4;
// [ICD 3.1 "a heartbeat every 1 s and housekeeping every 5 s"]
const uint16_t HEARTBEAT_PERIOD_MS    = 1000;
const uint16_t HOUSEKEEPING_PERIOD_MS = 5000;

// ==========================================================
// CAN IDENTIFIERS
// ==========================================================

// STM32 -> this board
const uint16_t ID_TC_START          = 0x100;  // [ICD 3.3 "0x100 | TC_START | 8"]
const uint16_t ID_TC_DATA           = 0x101;  // [ICD 3.3 "0x101 | TC_DATA | 4, 6 or 8"]
const uint16_t ID_STATUS_REQ        = 0x102;  // [ICD 3.3 "0x102 | STATUS_REQ | 0"]
const uint16_t ID_RESULT_REQ        = 0x103;  // [ICD 3.3 "0x103 | RESULT_REQ | 1"]
const uint16_t ID_TM_ACK            = 0x120;  // [ICD 3.3 "0x120 | TM_ACK | 3"]
const uint16_t ID_TM_NACK           = 0x121;  // [ICD 3.3 "0x121 | TM_NACK | 3"]
const uint16_t ID_HEARTBEAT_NUCLEO  = 0x300;  // [ICD 3.3 "0x300 | HEARTBEAT_NUCLEO | 4"]

// This board -> STM32. TM_IMU is left out: [ICD 3.3 "0x211 | TM_IMU (optional)"], and the
// WP3 page has no task for it.
const uint16_t ID_ACK               = 0x110;  // [ICD 3.3 "0x110 | ACK | 3"]
const uint16_t ID_NACK              = 0x111;  // [ICD 3.3 "0x111 | NACK | 3"]
const uint16_t ID_TC_RESULT         = 0x112;  // [ICD 3.3 "0x112 | TC_RESULT | 3"]
const uint16_t ID_ACK_STORED        = 0x113;  // [ICD 3.3 "0x113 | ACK_STORED | 3"]
const uint16_t ID_TM_STATUS         = 0x210;  // [ICD 3.3 "0x210 | TM_STATUS | 8"]
const uint16_t ID_TM_START          = 0x212;  // [ICD 3.3 "0x212 | TM_START | 8"]
const uint16_t ID_TM_DATA           = 0x213;  // [ICD 3.3 "0x213 | TM_DATA | 4, 6 or 8"]
const uint16_t ID_HEARTBEAT_NANO    = 0x301;  // [ICD 3.3 "0x301 | HEARTBEAT_NANO | 4"]

// ==========================================================
// FRAME SIZES (data bytes)
// ==========================================================

// Same tables as the identifiers above: [ICD 3.3 "Data bytes (DLC)"]
const uint8_t MAX_FRAME_SIZE        = 8;      // [ICD 3.3 "A CAN frame holds at most 8 data bytes"]
const uint8_t START_SIZE            = 8;
const uint8_t REPLY_SIZE            = 3;      // [ICD 3.3 "All replies have three bytes"]
const uint8_t RESULT_REQ_SIZE       = 1;
const uint8_t STATUS_REQ_SIZE       = 0;
const uint8_t STATUS_SIZE           = 8;
const uint8_t HEARTBEAT_SIZE        = 4;

// ==========================================================
// START AND DATA FRAMES
// ==========================================================

// Byte positions in TC_START and TM_START
const uint8_t START_VERSION         = 0;      // [ICD 3.3 "0 | VERSION | Always 01"]
const uint8_t START_MSG_ID          = 1;      // [ICD 3.3 "1 | MSG_ID | Transaction ID"]
const uint8_t START_FLAGS           = 2;      // [ICD 3.3 "2 | FLAGS | Kind of message, see below"]
const uint8_t START_LENGTH_HIGH     = 3;      // [ICD 3.3 "3–4 | LENGTH | Original payload length L"]
const uint8_t START_LENGTH_LOW      = 4;      // high byte first: [ICD 3.1 "High byte first"]
const uint8_t START_TOTAL_FRAMES    = 5;      // [ICD 3.3 "5 | TOTAL_FRAMES | Number of DATA frames"]
const uint8_t START_CRC             = 6;      // [ICD 3.3 "6–7 | CRC | CRC of the complete message"]

const uint8_t VERSION               = 0x01;   // [ICD 3.3 "0 | VERSION | Always 01"]
// [ICD 3.3 "TC_START | 03 | 01 TC"] and [ICD 3.3 "TM_START | 03 | 04 DONE"]
const uint8_t FLAGS_COMMAND         = 0x03;
// [ICD 3.3 "TC_START | 01 | 07 TEST_DATA"] and [ICD 3.3 "TM_START | 01 | 05 TM"]
const uint8_t FLAGS_DATA            = 0x01;

using ::MAX_PAYLOAD;                          // [ICD 3.1 "100 original bytes per message"]
const uint8_t DATA_HEADER           = 2;      // [ICD 3.3 "2–7 | DATA | 1, 2 or 3 Hamming codewords"]
const uint8_t BYTES_PER_FRAME       = 3;      // [ICD 3.3 "carries 3 original bytes"]

// Special SEQ values
const uint8_t SEQ_START             = 0xFF;   // [ICD 3.3 "FF | The START frame"]
const uint8_t SEQ_MESSAGE           = 0xFE;   // [ICD 3.3 "FE | The complete message"]

// Byte 2 of ACK [ICD 3.3 "00 accepted, 01 identical duplicate"] and of ACK_STORED
// [ICD 3.3 "00 newly saved, 01 already saved"]
const uint8_t REPLY_NEW             = 0x00;
const uint8_t REPLY_DUPLICATE       = 0x01;

// ==========================================================
// MESSAGE TYPES AND RESERVED ID
// ==========================================================

// Not sent over CAN, but part of the CRC: [ICD 3.5 "On CAN there is no TYPE byte, so we work
// it out from the START frame and its FLAGS"]
using ::TYPE_TC;                              // [ICD 3.2 "01 | TC | Carry out this command"]
const uint8_t TYPE_DONE             = 0x04;   // [ICD 3.2 "04 | DONE | This is the final result"]
const uint8_t TYPE_TM               = 0x05;   // [ICD 3.2 "05 | TM | This is a health report"]
using ::TYPE_TEST_DATA;                       // [ICD 3.2 "07 | TEST_DATA | Carry this text"]

// [ICD 3.2 "FF is reserved for housekeeping and STATUS_REQ, which belong to no command"]
const uint8_t MSG_ID_HOUSEKEEPING   = 0xFF;
// The same value in the heartbeat: [ICD 3.3 "Last MSG_ID, or FF if there is none"]
const uint8_t MSG_ID_NONE           = 0xFF;

// ==========================================================
// COMMANDS AND RESULTS
// ==========================================================

const uint8_t CMD_TEST_DATA         = 0x00;   // [ICD 3.4 "Its result uses CMD = 00"]
const uint8_t CMD_PING              = 0x01;   // [ICD 3.4 "01 | PING | None | 1"]
const uint8_t CMD_GET_STATUS        = 0x02;   // [ICD 3.4 "02 | GET_STATUS | None | 1"]
const uint8_t CMD_SET_OUTPUT        = 0x03;   // [ICD 3.4 "03 | SET_OUTPUT | Output ID (1), state (1) | 3"]
const uint8_t CMD_GET_OUTPUT        = 0x04;   // [ICD 3.4 "04 | GET_OUTPUT | Output ID (1) | 2"]
const uint8_t CMD_GET_FAULT_COUNTERS = 0x05;  // [ICD 3.4 "05 | GET_FAULT_COUNTERS | None | 1"]

// [ICD 3.4 "output ID 00 is the only output, and its state is 00 (OFF) or 01 (ON)"]
const uint8_t OUTPUT_ID             = 0x00;
const uint8_t OUTPUT_OFF            = 0x00;
const uint8_t OUTPUT_ON             = 0x01;

using ::RESULT_SUCCESS;                       // [ICD 3.4 "00 | Success"]
const uint8_t RESULT_UNSUPPORTED    = 0x01;   // [ICD 3.4 "01 | Unsupported command"]
const uint8_t RESULT_EXEC_FAILED    = 0x02;   // [ICD 3.4 "02 | Execution failed"]

// Largest result: result code and CMD (2 bytes), then [ICD 3.4 "Five counters of 4 bytes (20)"]
using ::MAX_RESULT;

// ==========================================================
// HEALTH, FLAGS AND HOUSEKEEPING
// ==========================================================

// [ICD 3.3 "Health: 00 healthy, 01 degraded, 02 error"]
const uint8_t HEALTH_HEALTHY        = 0x00;
const uint8_t HEALTH_DEGRADED       = 0x01;
const uint8_t HEALTH_ERROR          = 0x02;

// [ICD 3.3 "bit 0 = ready, bit 1 = receiving a message, bit 2 = IMU available, bit 3 = CAN
// error, bit 4 = previous reset"]. Bit 2 stays zero: there is no IMU task in WP3.
const uint8_t FLAG_READY            = 0x01;
const uint8_t FLAG_RECEIVING        = 0x02;
const uint8_t FLAG_CAN_ERROR        = 0x08;
const uint8_t FLAG_PREVIOUS_RESET   = 0x10;

const uint8_t HOUSEKEEPING_SIZE     = 27;     // [ICD 3.4 "Housekeeping record (27 bytes)"]
const uint8_t NODE_NANO             = 0x02;   // [ICD 3.4 "01 STM32, 02 Nano"]

// ==========================================================
// PROTECTED DATA
// ==========================================================

// The rest of Hamming and CRC-16 is in Jos's codec.h
const uint8_t CODEWORD_SIZE         = 2;      // [ICD 3.5 "It is sent in 2 bytes, and the 3 unused bits are zero"]

// ==========================================================
// ERROR CODES
// ==========================================================

// Codes 0C (sensor), 0E (reset detected), 10 (bus-off) and 14 (uncertain)
// are not listed. This program never makes them itself.
using ::ERR_NONE;                             // [ICD 3.5 "00 | No error"]
const uint8_t ERR_CRC               = 0x01;   // [ICD 3.5 "01 | CRC error"]
const uint8_t ERR_HAMMING           = 0x02;   // [ICD 3.5 "02 | Hamming error that cannot be corrected"]
const uint8_t ERR_SEQUENCE          = 0x03;   // [ICD 3.5 "03 | Sequence error"]
const uint8_t ERR_LENGTH            = ERR_INVALID_LENGTH;   // [ICD 3.5 "04 | Invalid length or framing"]
const uint8_t ERR_VERSION           = 0x05;   // [ICD 3.5 "05 | Unsupported version"]
const uint8_t ERR_COMMAND           = ERR_INVALID_COMMAND;   // [ICD 3.5 "06 | Invalid command"]
using ::ERR_BUSY;                             // [ICD 3.5 "07 | Receiver busy"]
const uint8_t ERR_EXECUTION         = 0x08;   // [ICD 3.5 "08 | Execution error"]
const uint8_t ERR_MESSAGE_TIMEOUT   = 0x09;   // [ICD 3.5 "09 | Message timeout"]
const uint8_t ERR_CHARACTER         = 0x0A;   // [ICD 3.5 "0A | Invalid character"]
using ::ERR_LINK_TIMEOUT;                     // [ICD 3.5 "0B | Link timeout"]
using ::ERR_STORAGE;                          // [ICD 3.5 "0D | Storage error"]
const uint8_t ERR_FLAGS             = 0x0F;   // [ICD 3.5 "0F | Invalid flags"]
const uint8_t ERR_HEARTBEAT         = 0x11;   // [ICD 3.5 "11 | Heartbeat missing"]
const uint8_t ERR_STORAGE_FULL      = 0x12;   // [ICD 3.5 "12 | Storage really full"]
using ::ERR_ID_CONFLICT;                      // [ICD 3.5 "13 | ID conflict"]
const uint8_t ERR_PARAMETER         = 0x15;   // [ICD 3.5 "15 | Invalid parameter"]
using ::ERR_UNKNOWN_ID;                       // [ICD 3.5 "16 | Unknown or stale transaction ID"]

}  // namespace icd
