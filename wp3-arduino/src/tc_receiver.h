/*
 * tc_receiver.h: rebuilds one telecommand or TEST_DATA message.
 *
 * Responsibilities
 *   - check TC_START and TC_DATA frames and answer each one with ACK or NACK
 *   - repair the Hamming words, collect the bytes, check the CRC and the command
 *   - drop a message that stops halfway
 * Not here
 *   - deciding whether an ID is new, duplicate or stale: WP4 does that
 *
 * Input:  onFrame() with a received frame, checkTimeout() in every loop
 * Output: replies to send, and the finished message after onFrame() returned true
 * Source: [WP3 "Implement CAN TC_START/TC_DATA reception, sequence checks, segment ACK/NACK and
 *         reassembly."]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "can_frame.h"
#include "diagnostics.h"
#include "icd.h"

// Replies to one frame. The last segment can cause an ACK and a NACK for the whole message.
struct Replies {
    uint8_t  count;
    CanFrame frame[2];
    void add(const CanFrame& f) { if (count < 2) frame[count++] = f; }
};

class TcReceiver {
public:
    explicit TcReceiver(Diagnostics& diagnostics);

    // Returns true when a complete, checked message is ready to be offered to WP4.
    bool onFrame(const CanFrame& frame, uint32_t nowMs, Replies& replies);
    void checkTimeout(uint32_t nowMs, Replies& replies);

    bool receiving() const { return state_ == RECEIVING; }

    // The finished message: valid until the next TC_START is accepted.
    uint8_t type() const { return type_; }
    uint8_t msgId() const { return start_[icd::START_MSG_ID]; }
    uint8_t length() const { return start_[icd::START_LENGTH_LOW]; }
    uint8_t lastSeq() const { return (uint8_t)(total() - 1); }
    const uint8_t* payload() const { return payload_; }

private:
    enum State : uint8_t { IDLE, RECEIVING, COMPLETE };

    void onStart(const CanFrame& frame, uint32_t nowMs, Replies& replies);
    bool onData(const CanFrame& frame, uint32_t nowMs, Replies& replies);
    bool finish(Replies& replies);
    void nack(uint8_t msgId, uint8_t seq, uint8_t error, Replies& replies);
    uint8_t total() const { return start_[icd::START_TOTAL_FRAMES]; }

    Diagnostics& diagnostics_;
    State    state_;
    uint8_t  type_;
    uint8_t  nextSeq_;
    uint32_t lastNewDataMs_;
    // Fixed buffers: [WP3 "prefer fixed-size buffers, process Hamming codewords as they arrive"]
    uint8_t  start_[icd::START_SIZE];     // the accepted TC_START, as received
    uint8_t  payload_[icd::MAX_PAYLOAD];  // decoded bytes
};
