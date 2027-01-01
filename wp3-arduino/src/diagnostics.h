/*
 * diagnostics.h: counters and last error for the telemetry.
 *
 * Owns
 *   - the counters that this program raises itself. They live in RAM and start at 0
 *     [WP4-README "The other four counters start at 0 again."]
 * Not here
 *   - reset count and storage errors: WP4 keeps those
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "wp3_config.h"

struct Diagnostics {
    uint8_t  lastError;           // [ICD 3.4 "LAST_ERROR | Most recent error code"]
    uint32_t acceptedSegments;    // [ICD 3.3 "3 | Accepted segments"], see [P-22]
    uint32_t crcErrors;           // [ICD 3.3 "4 | CRC errors"]
    uint32_t resends;             // [ICD 3.4 "RESEND_COUNT | Retransmissions"], see [P-22]
    uint32_t faultyMessages;      // [ICD 3.4 "FAULTY_MESSAGE_COUNT | Faulty messages"], see [P-07]
    uint32_t correctedCodewords;  // [ICD 3.4 "FEC_CORRECTED_COUNT | Codewords repaired by Hamming"]

    // [ICD 3.4 "Counters are unsigned, high byte first, and stop at their maximum"]
    static void add(uint32_t& counter) {
        if (counter != 0xFFFFFFFFUL) counter++;
    }

    // [ICD 3.3 "Our own diagnostic counters stop at 255 instead of going back to 0"]
    static uint8_t toByte(uint32_t counter) { return counter > 255 ? 255 : (uint8_t)counter; }

    // Every error of this program passes here, so all counters agree. [P-07]
    void error(uint8_t code) {
        lastError = code;
        if (code == icd::ERR_CRC) add(crcErrors);
        if (cfg::countsAsFaulty(code)) add(faultyMessages);
    }
};
