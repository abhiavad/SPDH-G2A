/*
 * usb_tests.h: the tests that run over USB, without a CAN module [P-29].
 *
 * Responsibilities
 *   - read a letter from the Serial Monitor and start what belongs to it
 *   - run the whole program through a series of tests and compare each answer with the ICD
 *   - let the board hang at a chosen moment, so that only the watchdog can help
 * Not here
 *   - how the STM32 behaves: stm32_partner
 *   - real CAN: speed, wiring, bus errors and the CAN chip are not tested
 *
 * Input:  letters, see help() in usb_tests.cpp
 * Output: text on the Serial Monitor
 *
 * [OWN] The whole file is a test aid.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <Arduino.h>
#include "../board/serial_monitor.h"
#include "../program/fault_hook.h"
#include "stm32_partner.h"

class UsbTests : public Stm32Partner {
public:
    UsbTests();

    bool begin();  // prints the letters
    void connect(FaultHook& faults, Memory& memory, const SerialMonitor& monitor) {
        faults_ = &faults;
        memory_ = &memory;
        monitor_ = &monitor;
    }
    void poll(uint32_t nowMs);  // once per loop, before the program
    void loopTook(uint32_t ms) { if (ms > longestLoop_) longestLoop_ = ms; }

private:
    enum Message : uint8_t {
        PING, OUTPUT_ON, OUTPUT_OFF, GET_OUTPUT, GET_STATUS, GET_COUNTERS, TEXT_100,
        UNKNOWN_COMMAND, BAD_CHARACTER, ONLY_START, ASK_RESULT, ASK_STATUS
    };
    enum Id : uint8_t { NEW_ID, SAME_ID, OLD_ID };
    enum Freeze : uint8_t { NO_FREEZE, FREEZE_STORED, FREEZE_STARTED, FREEZE_NOW };

    struct Test {
        const __FlashStringHelper* name;
        Message message;
        Id      id;
        char    fault;    // see makeFault(), 0 = none
        uint8_t events;   // exactly these events
        uint8_t nack;     // exactly this NACK code, 0 = none
        bool    refused;  // true = ends with the NACK, false = ends with a result
    };

    static Test testNumber(uint8_t number);
    void readLetter();
    bool canStart();
    void startTest(const Test& test);
    void makeFault(char fault);
    uint8_t fillPayload(Message message);  // returns the length
    void finishTest(bool ok);
    void showResult();
    bool resultIsRight() const;

    // From Stm32Partner
    void onFrame(char direction, const CanFrame& frame) override;
    void onStored() override;
    void onRefused() override { finishTest(test_.refused); }
    void onNoAnswer() override { finishTest(false); }
    void onTelemetry(uint8_t type) override;

    FaultHook* faults_;
    Memory*    memory_;
    const SerialMonitor* monitor_;
    uint32_t   longestLoop_;
    bool       showFrames_;
    Freeze     freeze_;

    // The running test
    Test     test_;
    bool     running_;
    bool     finished_;  // the result waits until the program has told about its frames
    bool     ok_;
    uint8_t  number_;  // 0 = no series running
    uint8_t  passed_;
    uint32_t testMs_;  // start of this test
};
