// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "command_executor.h"
#include "../../wp2_jos/codec.h"
#include "../../wp4_lucho/storage.h"
#include "wp3_config.h"

static_assert(icd::MAX_RESULT == 2 + 5 * 4, "the largest result is GET_FAULT_COUNTERS");

// [P-05]
void CommandExecutor::begin() {
    if (!output_.set(cfg::OUTPUT_AFTER_RESET)) diagnostics_.error(icd::ERR_EXECUTION);
}

// ==========================================================
// CHOOSE THE COMMAND
// ==========================================================

// Byte 0 is the result code, byte 1 the command. The functions below fill in the rest and
// return the total length. [ICD 3.4 "On success: the result data from the table above. On
// failure: one error code"]
uint8_t CommandExecutor::execute(const Record& command, uint8_t* result) {
    result[0] = icd::RESULT_SUCCESS;
    if (command.type == icd::TYPE_TEST_DATA) return testData(command, result);

    const uint8_t* p = command.payload;
    result[1] = p[0];
    switch (p[0]) {
        case icd::CMD_PING:               return 2;  // [ICD 3.4 "01 | PING | None | 1 | None"]
        case icd::CMD_GET_STATUS:         return getStatus(result);
        case icd::CMD_SET_OUTPUT:         return setOutput(p, result);
        case icd::CMD_GET_OUTPUT:         return getOutput(p, result);
        case icd::CMD_GET_FAULT_COUNTERS: return getFaultCounters(result);
        // checkCommand() refuses unknown commands earlier [P-13]. This is only a safeguard.
        default: return failed(icd::RESULT_UNSUPPORTED, icd::ERR_COMMAND, result);
    }
}

// ==========================================================
// THE COMMANDS
// ==========================================================

// [ICD 3.4 "Its result uses CMD = 00, and returns the original length (2 bytes) and the CRC-16
// of the rebuilt text (2 bytes)."]
uint8_t CommandExecutor::testData(const Record& command, uint8_t* r) {
    r[1] = icd::CMD_TEST_DATA;
    put16(&r[2], command.payloadLength);
    put16(&r[4], codec::crc16(command.payload, command.payloadLength));
    return 6;
}

// [ICD 3.4 "Health (1), flags (1), uptime (2), buffer occupancy (2)"]
uint8_t CommandExecutor::getStatus(uint8_t* r) {
    // "Buffer occupancy" leaves out this command itself, because the example does:
    // [ICD 3.4 "success, GET_STATUS, healthy, ready, running for 120 s, no pending records"]
    const uint16_t pending = store_.pendingRecords();
    r[2] = telemetry_.health();
    r[3] = telemetry_.flags();
    put16(&r[4], telemetry_.uptimeSeconds());
    put16(&r[6], pending > 0 ? pending - 1 : 0);
    return 8;
}

// [ICD 3.4 "03 | SET_OUTPUT | Output ID (1), state (1) | 3 | Output ID (1), state (1)"]
uint8_t CommandExecutor::setOutput(const uint8_t* p, uint8_t* r) {
    if (!output_.set(p[2])) {
        // [ICD 3.4 "02 03 08: execution failed, SET_OUTPUT, error 08 (execution error)"]
        diagnostics_.error(icd::ERR_EXECUTION);
        return failed(icd::RESULT_EXEC_FAILED, icd::ERR_EXECUTION, r);
    }
    r[2] = p[1];
    r[3] = p[2];
    return 4;
}

// [ICD 3.4 "04 | GET_OUTPUT | Output ID (1) | 2 | Output ID (1), state (1)"]
uint8_t CommandExecutor::getOutput(const uint8_t* p, uint8_t* r) {
    r[2] = p[1];
    r[3] = output_.get();
    return 4;
}

// [ICD 3.4 "Five counters of 4 bytes (20): resets, resends, faulty messages, FEC-corrected,
// storage errors"]. Written with Lucho's function [WP4-CODE storage.h "Split a number into 4
// bytes (high byte first), and put it together again."].
uint8_t CommandExecutor::getFaultCounters(uint8_t* r) {
    const Counters& counters = store_.counters();
    putNumber(&r[2], counters.resets);
    putNumber(&r[6], counters.resends);
    putNumber(&r[10], counters.faultyMessages);
    putNumber(&r[14], counters.fecCorrected);
    putNumber(&r[18], counters.storageErrors);
    return icd::MAX_RESULT;
}

// [ICD 3.4 "On failure: one error code"]
uint8_t CommandExecutor::failed(uint8_t resultCode, uint8_t error, uint8_t* r) {
    r[0] = resultCode;
    r[2] = error;
    return 3;
}
