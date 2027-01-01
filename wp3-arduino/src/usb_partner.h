/*
 * usb_partner.h: plays the STM32 on the Uno itself, for the USB test build [P-29].
 *
 * Responsibilities
 *   - be the CanPort of the program, so that all other source files run unchanged
 *   - send commands as the STM32 would: one frame, wait for the ACK, retry after 250 ms
 *   - run the tests, compare each answer with the ICD and print the result over USB
 * Not here
 *   - real CAN: speed, wiring, bus errors and the CAN chip are not tested
 *   - Jos's STM32 code: this is a small stand-in, written from the same ICD
 *
 * Input:  letters from the Serial Monitor (see help() in usb_partner.cpp)
 * Output: text on the Serial Monitor
 *
 * [OWN] The whole file is a test aid. It is left out of the real program.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include "wp3_config.h"
#if WP3_USB_TEST
#include <Arduino.h>
#include "fault_hook.h"
#include "interfaces.h"

class UsbPartner : public CanPort {
public:
    UsbPartner();

    bool begin();
    void connect(FaultHook& faults) { faults_ = &faults; }
    void poll(uint32_t nowMs);          // once per loop, before the program
    void loopTook(uint32_t ms) { if (ms > longestLoop_) longestLoop_ = ms; }

    // CanPort: "receive" and "send" are seen from the program under test
    bool receive(CanFrame& frame) override;
    bool send(const CanFrame& frame) override;
    uint8_t transmitErrors() override { return 0; }  // there is no CAN chip
    uint8_t receiveErrors() override { return 0; }
    bool hasError() override { return false; }

    enum Message : uint8_t {
        PING, OUTPUT_ON, OUTPUT_OFF, GET_OUTPUT, GET_STATUS, GET_COUNTERS, TEXT_100,
        UNKNOWN_COMMAND, BAD_CHARACTER, ONLY_START, ASK_RESULT, ASK_STATUS
    };
    enum Id : uint8_t { NEW_ID, SAME_ID, OLD_ID };
    // What must happen besides the end result
    enum Event : uint8_t { DUPLICATE_ACK = 1, STORED_TWICE = 2, SENT_AGAIN = 4 };

    struct Test {
        const __FlashStringHelper* name;
        Message message;
        Id      id;
        char    fault;    // digit for the fault hook, 0 = none
        uint8_t events;   // exactly these events
        uint8_t nack;     // exactly this NACK code, 0 = none
        bool    refused;  // true = ends with the NACK, false = ends with a result
    };

private:
    enum Step : uint8_t { IDLE, WAIT_ACK, WAIT_STORED, WAIT_ANSWER };
    enum Freeze : uint8_t { NO_FREEZE, FREEZE_STORED, FREEZE_STARTED, FREEZE_NOW };

    void readLetter();
    void startTest(const Test& test);
    void finishTest(bool ok);
    void sendPiece();
    void sendAgain(bool wholeMessage);
    void give(const CanFrame& frame);
    void onAck(const CanFrame& frame);
    void onNack(const CanFrame& frame);
    void onTelemetryStart(const CanFrame& frame);
    void onTelemetryData(const CanFrame& frame);
    void onTelemetryComplete(uint8_t type);
    bool resultIsRight() const;
    void print(char direction, const CanFrame& frame);

    FaultHook* faults_;
    uint32_t nowMs_;
    uint32_t testMs_;     // start of this test
    uint32_t pieceMs_;    // last frame sent
    uint32_t longestLoop_;

    // The running test
    Test    test_;
    uint8_t testNumber_;  // 0 = no series running
    uint8_t passed_;
    Step    step_;
    uint8_t msgId_;
    uint8_t seq_;
    uint8_t attempts_;
    uint8_t events_;
    uint8_t lastNack_;
    bool    statusSeen_;
    Freeze  freeze_;
    bool    showFrames_;

    // The board under test
    bool    heartbeatSeen_;
    uint8_t health_;
    uint8_t lastId_;      // FF = none

    // The telemetry message that is coming in
    uint8_t tmStart_[icd::START_SIZE];
    uint8_t tm_[icd::HOUSEKEEPING_SIZE];
    uint8_t tmNext_;

    // Frames on their way to the program. [OWN] At most a data frame and three confirmations.
    CanFrame inbox_[4];
    uint8_t  inboxCount_;
};
#endif
