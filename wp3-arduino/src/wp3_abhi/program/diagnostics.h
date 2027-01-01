/*
 * diagnostics.h: counts errors and remembers the last one, for the telemetry.
 *
 * Owns
 *   - the last error and the two counters that only WP3 reports. They live in RAM and start at 0
 * Not here
 *   - the five counters of GET_FAULT_COUNTERS: Lucho's struct. This file adds to them, as he asks
 *     [WP4-CODE fdir.h "resends, faultyMessages and fecCorrected itself."]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "../../wp4_lucho/fdir.h"
#include "icd.h"

struct Diagnostics {
    explicit Diagnostics(Counters& wp4Counters)
        : lastError(icd::ERR_NONE), acceptedSegments(0), crcErrors(0), counters(wp4Counters) {}

    uint8_t   lastError;         // [ICD 3.4 "LAST_ERROR | Most recent error code"]
    uint32_t  acceptedSegments;  // [ICD 3.3 "3 | Accepted segments"], see [P-22]
    uint32_t  crcErrors;         // [ICD 3.3 "4 | CRC errors"]
    Counters& counters;

    // [ICD 3.4 "Counters are unsigned, high byte first, and stop at their maximum"]
    static void add(uint32_t& counter) {
        if (counter != 0xFFFFFFFFUL) counter++;
    }

    // [ICD 3.3 "Our own diagnostic counters stop at 255 instead of going back to 0"]
    static uint8_t toByte(uint32_t counter) { return counter > 255 ? 255 : (uint8_t)counter; }

    // What happened. Nothing else in this program changes these counters [P-22].
    // [ICD 3.5 "Correct it and increase the corrected counter"]
    void repaired(uint16_t codewords) {
        while (codewords--) add(counters.fecCorrected);
    }
    void segmentAccepted() { add(acceptedSegments); }
    void sentAgain() { add(counters.resends); }

    // Every error of this program passes here, so all counters agree.
    void error(uint8_t code) {
        lastError = code;
        if (code == icd::ERR_CRC) add(crcErrors);
        if (countsAsFaulty(code)) add(counters.faultyMessages);
    }

    // [P-07] Every frame or message that is refused for its content. Why: the ICD only says
    // [ICD 3.4 "FAULTY_MESSAGE_COUNT | Faulty messages"].
    static bool countsAsFaulty(uint8_t code) {
        switch (code) {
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
};
