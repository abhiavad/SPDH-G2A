// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "command_check.h"
#include "icd.h"

// [ICD 3.2 "1–100 characters: A–Z, a–z, 0–9"]
static bool isAllowedCharacter(uint8_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

// [ICD 3.5 "0A | Invalid character"]
static uint8_t checkText(const uint8_t* text, uint8_t length) {
    for (uint8_t i = 0; i < length; i++) {
        if (!isAllowedCharacter(text[i])) return icd::ERR_CHARACTER;
    }
    return icd::ERR_NONE;
}

uint8_t checkCommand(uint8_t type, const uint8_t* payload, uint8_t length) {
    // [ICD 3.3 "Original payload length L, from 1 to 100"]
    if (length == 0 || length > icd::MAX_PAYLOAD) return icd::ERR_LENGTH;
    if (type == icd::TYPE_TEST_DATA) return checkText(payload, length);

    // [ICD 3.4 "The first payload byte is always the command code (CMD)."]
    // The sizes are the column [ICD 3.4 "Total bytes"].
    uint8_t expected;
    switch (payload[0]) {
        case icd::CMD_PING:
        case icd::CMD_GET_STATUS:
        case icd::CMD_GET_FAULT_COUNTERS: expected = 1; break;
        case icd::CMD_GET_OUTPUT:         expected = 2; break;
        case icd::CMD_SET_OUTPUT:         expected = 3; break;
        // [P-13] PROVISIONAL. NACK 06 before saving, not result code 01 after it.
        // Why: the ICD has both, [ICD 3.5 "06 | Invalid command"] and
        // [ICD 3.4 "01 | Unsupported command"]. Who decides: Jos and Abhi.
        default: return icd::ERR_COMMAND;
    }
    if (length != expected) return icd::ERR_LENGTH;

    // [ICD 3.5 "15 | Invalid parameter"]
    if (expected >= 2 && payload[1] != icd::OUTPUT_ID) return icd::ERR_PARAMETER;
    if (expected == 3 && payload[2] > icd::OUTPUT_ON) return icd::ERR_PARAMETER;
    return icd::ERR_NONE;
}
