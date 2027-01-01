/*
 * stm32_partner.h: plays the STM32 on the Uno itself, for the USB tests [P-29].
 *
 * Responsibilities
 *   - be the CanPort of the program, so that all other source files run unchanged
 *   - send one message as the STM32 would: one frame, wait for the ACK, retry after 250 ms
 *   - damage one frame on the way, when a test asks for it
 *   - answer heartbeats and confirm telemetry
 *   - tell the tests what happened, through the functions at the end of the class
 * Not here
 *   - which messages are sent and what the answer must be: usb_tests
 *   - Jos's STM32 code: this is a small stand-in, written from the same ICD
 *
 * [OWN] The whole file is a test aid.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include "../program/interfaces.h"

class Stm32Partner : public CanPort {
public:
    Stm32Partner();

    // CanPort: "receive" and "send" are seen from the program under test
    bool receive(CanFrame& frame) override;
    bool send(const CanFrame& frame) override;
    uint8_t transmitErrors() override { return 0; }  // there is no CAN chip
    uint8_t receiveErrors() override { return 0; }
    bool hasError() override { return false; }

protected:
    // What happened besides the end result
    enum Event : uint8_t { DUPLICATE_ACK = 1, STORED_TWICE = 2, SENT_AGAIN = 4 };

    void checkTimeouts(uint32_t nowMs);  // once per loop
    // `startOnly`: send the START frame and then stay silent.
    void sendMessage(uint8_t type, uint8_t msgId, uint8_t length, bool startOnly);  // content in payload_
    void sendRequest(uint16_t id, uint8_t msgId);  // RESULT_REQ or STATUS_REQ
    // The next frame with this CAN ID arrives damaged: `wrongBits` are the changed bits of one byte.
    void damageNext(uint16_t id, uint8_t byte, uint8_t wrongBits);
    void stop() { step_ = IDLE; }
    bool idle() const { return step_ == IDLE; }
    bool waitsForAnswer() const { return step_ == WAIT_ANSWER; }

    // For the tests
    virtual void onFrame(char direction, const CanFrame& frame) = 0;
    virtual void onStored() = 0;                    // ACK_STORED is on its way, for any message
    virtual void onRefused() = 0;                   // NACK that may not be retried
    virtual void onNoAnswer() = 0;                  // all attempts are used
    virtual void onTelemetry(uint8_t type) = 0;     // a complete DONE or TM message, in tm_

    uint8_t  payload_[icd::MAX_PAYLOAD];
    uint8_t  msgId_;
    uint8_t  events_;
    uint8_t  lastNack_;
    bool     statusSeen_;     // TM_STATUS
    uint8_t  statusRepaired_; // the repaired codewords in it
    bool     heartbeatSeen_;
    uint8_t  health_;         // from the heartbeat
    uint8_t  lastId_;         // the last saved ID, FF = none
    uint32_t nowMs_;

    // The telemetry message that came in
    uint8_t tmStart_[icd::START_SIZE];
    uint8_t tm_[icd::HOUSEKEEPING_SIZE];

private:
    enum Step : uint8_t { IDLE, WAIT_ACK, WAIT_STORED, WAIT_ANSWER };

    void sendPiece();
    void sendAgain(bool wholeMessage);
    void give(const CanFrame& frame);
    void onAck(const CanFrame& frame);
    void onNack(const CanFrame& frame);
    void onAckStored(const CanFrame& frame);
    void onHeartbeat(const CanFrame& frame);
    void onTelemetryStart(const CanFrame& frame);
    void onTelemetryData(const CanFrame& frame);

    // The message that is being sent
    Step     step_;
    uint8_t  type_;
    uint8_t  length_;
    bool     startOnly_;
    uint8_t  seq_;
    uint8_t  attempts_;
    uint32_t pieceMs_;  // last frame sent
    uint16_t damagedId_;  // 0 = none
    uint8_t  damagedByte_;
    uint8_t  wrongBits_;

    uint8_t  tmNext_;

    // Frames on their way to the program. At most a data frame and three confirmations.
    CanFrame inbox_[4];
    uint8_t  inboxCount_;
};
