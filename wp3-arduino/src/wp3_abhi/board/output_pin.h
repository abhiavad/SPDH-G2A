/*
 * output_pin.h: OutputPort for the demo output on a real pin [P-04].
 *
 * Responsibilities
 *   - switch the pin and remember its state
 * Source: [ICD 3.4 "output ID 00 is the only output, and its state is 00 (OFF) or 01 (ON)"] and
 *         [WP3 "Use an absolute output command (SET on/off), not a toggle"]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <Arduino.h>
#include "../program/interfaces.h"

class OutputPin : public OutputPort {
public:
    explicit OutputPin(uint8_t pin) : pin_(pin), state_(icd::OUTPUT_OFF) {}

    // [P-05] LOW first, so that the pin does not start as ON.
    void begin() {
        digitalWrite(pin_, LOW);
        pinMode(pin_, OUTPUT);
    }

    // [OWN] The pin is only written, not measured: this cannot detect a wiring fault.
    bool set(uint8_t state) override {
        digitalWrite(pin_, state == icd::OUTPUT_ON ? HIGH : LOW);
        state_ = state;
        return true;
    }

    uint8_t get() override { return state_; }

private:
    uint8_t pin_;
    uint8_t state_;
};
