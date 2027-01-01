/*
 * fault_hook.h: damages received frames on purpose, for the fault tests.
 *
 * Responsibilities
 *   - change a frame BEFORE our own Hamming and CRC checks, so that those are tested and not
 *     only the CRC of the CAN hardware [INT "or before the receiver decodes it"]
 *   - lose a frame or a reply [INT "Suppress selected ACKs/frames independently."]
 *   - stay out of the final program: only compiled in when WP3_FAULT_INJECTION is 1 [P-10]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "can_frame.h"

enum FaultKind : uint8_t {
    FAULT_NONE,
    FAULT_FLIP_BITS,        // [ICD 3.6 "Hamming word 1484 → 1485 (one bit)"]: XOR one word with `mask`
    FAULT_MESSAGE_CRC,      // [ICD 3.6 "SET_OUTPUT CRC DEA2 → DEA3"]: XOR the CRC in TC_START
    FAULT_LOSE_SEGMENT,     // [INT "Duplicate or missing segment / ACK"]: ignore segment `seq`
    FAULT_LOSE_ACK,         // the same test: do not send the ACK for segment `seq`
    FAULT_LOSE_ACK_STORED   // [ICD 3.6 "Lose the ACK_STORED reply"]
};

class FaultHook {
public:
    FaultHook() : kind_(FAULT_NONE), seq_(0), word_(0), mask_(0), remaining_(0) {}

    // `times`: how many matching frames are affected before the fault stops.
    void arm(FaultKind kind, uint8_t seq, uint8_t word, uint16_t mask, uint8_t times);

    // Switches on one fault, once, with a digit from the Serial Monitor. False = unknown digit.
    bool armByDigit(char digit);

    bool onReceive(CanFrame& frame);     // false = treat the received frame as lost
    bool onSend(const CanFrame& frame);  // false = do not send this frame

private:
    bool use();

    FaultKind kind_;
    uint8_t   seq_;
    uint8_t   word_;
    uint16_t  mask_;
    uint8_t   remaining_;
};
