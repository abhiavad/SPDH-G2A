/*
 * tm_sender.h: sends one result or housekeeping record in TM_START and TM_DATA frames.
 *
 * Responsibilities
 *   - send one piece, wait for its TM_ACK, then send the next
 *     [ICD 3.1 "Send one piece, wait for the answer, then send the next"]
 *   - repeat a piece or the whole message after a timeout or TM_NACK, at most 4 attempts
 * Not here
 *   - making the content: command_executor and telemetry do that
 *
 * Input:  start() with the content, onAck() and onNack() with received frames
 * Output: poll() gives the next frame to send
 * Source: [WP3 "return TC_RESULT and the encoded DONE stream"]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "can_frame.h"
#include "diagnostics.h"
#include "icd.h"

class TmSender {
public:
    explicit TmSender(Diagnostics& diagnostics);

    // Copies the payload and aborts a running transfer:
    // [ICD 3.3 "Finish or abort one telemetry transfer before starting the next."]
    void start(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length);
    void abort() { state_ = IDLE; }

    bool active() const { return state_ != IDLE; }
    bool sendingResult() const { return active() && type_ == icd::TYPE_DONE; }
    uint8_t msgId() const { return msgId_; }

    void onAck(const CanFrame& frame);   // TM_ACK
    void onNack(const CanFrame& frame);  // TM_NACK
    // Returns true when `frame` must be sent now. Call only when it can be queued.
    bool poll(uint32_t nowMs, CanFrame& frame);

private:
    // WAIT_MESSAGE: all segments accepted, waiting for the final TM_ACK (SEQ FE).
    // HOLD: the STM32 answered "busy" or "full" [P-19].
    enum State : uint8_t { IDLE, SEND, WAIT_SEGMENT, WAIT_MESSAGE, HOLD };

    void moveTo(State state) { state_ = state; timerRestart_ = true; }
    void retrySegment();
    void retryMessage();
    void giveUp();

    Diagnostics& diagnostics_;
    State    state_;
    bool     timerRestart_;
    uint8_t  type_;
    uint8_t  msgId_;
    uint8_t  length_;
    uint8_t  seq_;              // SEQ_START or a segment number
    uint8_t  segmentAttempts_;
    uint8_t  messageAttempts_;
    uint32_t timerMs_;
    uint16_t crc_;
    uint8_t  payload_[icd::HOUSEKEEPING_SIZE];  // the largest message this board sends
};
