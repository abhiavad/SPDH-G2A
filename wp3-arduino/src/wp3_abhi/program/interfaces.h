/*
 * interfaces.h: what the program needs from the CAN driver, the output pin and storage.
 *
 * Responsibilities
 *   - keep the program logic free of hardware, so that a computer can test it
 *   - one interface per connection. The real one and the test stand-in both implement it
 *
 *   Interface      Real implementation
 *   CanPort        board/can_adafruit   (MCP2515)
 *   OutputPort     board/output_pin.h   (pin D4)
 *   CommandStore   wp4_store            (Lucho's WP4 code)
 *
 * [OWN] The split into interfaces is a choice of this program. The return values that
 * matter outside it have their source below.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "../../wp4_lucho/fdir.h"
#include "can_frame.h"
#include "icd.h"

// ==========================================================
// CAN DRIVER
// ==========================================================

// [WP3 "Configure MCP2515 via SPI and verify CAN module clock/baud settings"]
class CanPort {
public:
    virtual bool receive(CanFrame& frame) = 0;     // false = no frame waiting
    virtual bool send(const CanFrame& frame) = 0;  // false = not sent, try later
    virtual uint8_t transmitErrors() = 0;  // [ICD 3.4 "CAN_TEC | CAN transmit error counter"]
    virtual uint8_t receiveErrors() = 0;   // [ICD 3.4 "CAN_REC | CAN receive error counter"]
    virtual bool hasError() = 0;           // [ICD 3.3 "bit 3 = CAN error"]
};

// ==========================================================
// DEMO OUTPUT
// ==========================================================

// [ICD 3.4 "output ID 00 is the only output"]
class OutputPort {
public:
    virtual bool set(uint8_t state) = 0;  // false = execution failed
    virtual uint8_t get() = 0;
};

// ==========================================================
// PROBLEMS WITH RECEIVED FRAMES
// ==========================================================

// One received frame that was not right, and what this program did with it.
struct ProblemReport {
    enum Outcome : uint8_t { REPAIRED, REFUSED, IGNORED };

    CanFrame received;  // as it arrived. ID 0: no frame, the rest of a message did not come
    Outcome  outcome;
    uint8_t  nack[icd::REPLY_SIZE];  // the NACK that was sent, only for REFUSED
};

// Only for a person who watches. The program does the same when nobody listens.
class ProblemLog {
public:
    virtual void add(const ProblemReport& report) = 0;  // must return at once
};

// ==========================================================
// COMMAND STORAGE
// ==========================================================

// [WP3 "Integrate WP4's EEPROM storage interface"]. It contains no WP4 decisions. Record, Answer,
// Counters and the error codes are Lucho's own types, passed on unchanged.
class CommandStore {
public:
    enum Pending : uint8_t { NOTHING, READY, FAULT };

    // WP4 decides: [WP4 "Ask these questions in order. Stop at the first"].
    // "New" only after a verified save: [WP3 "Verify a complete committed record before sending
    // ACK_STORED"].
    virtual Answer offer(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length) = 0;

    // The saved command that must run now, read back and checked again [WP3 "verify CRC again
    // before execution"], with "started" saved. FAULT: do not execute
    // [WP4 "Saving "started" fails | Do not execute"].
    virtual Pending takePending(Record& command) = 0;

    // Retries belong to WP4 [WP4 "Try 3 times, then stay busy"]. False = not saved: do not
    // announce it [ICD 3.4 "Always save the result before announcing it"].
    virtual bool saveResult(uint8_t msgId, const uint8_t* result, uint8_t length) = 0;

    // For [ICD 3.3 "The Nano returns the saved TC_RESULT and full result"]. `result` needs room
    // for icd::MAX_RESULT bytes. `lastSeq` is the last segment of the command. Returns ERR_NONE
    // when there is a result, otherwise the error code for the NACK.
    virtual uint8_t findResult(uint8_t msgId, uint8_t* result, uint8_t& length, uint8_t& lastSeq) = 0;

    virtual uint8_t   lastMsgId() = 0;       // [ICD 3.3 "Last MSG_ID, or FF if there is none"]
    virtual uint16_t  pendingRecords() = 0;  // [ICD 3.4 "BUFFER_USED | Pending records"]
    virtual bool      damaged() = 0;         // [WP4 "Is my memory damaged?"]
    virtual Counters& counters() = 0;        // [WP4-CODE fdir.h "The five counters of GET_FAULT_COUNTERS."]
};
