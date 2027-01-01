/*
 * command_executor.h: carries out one saved command and builds its result.
 *
 * Input:  a command that WP4 read back and checked
 * Output: the decoded DONE payload [ICD 3.4 "RESULT_CODE"], [ICD 3.4 "CMD: the command this
 *         result belongs to"], then the result data or one error code
 * Not here
 *   - saving or sending the result: uno_node does that
 *
 * Source: [WP3 "Implement PING, GET_STATUS, SET_OUTPUT, GET_OUTPUT, GET_FAULT_COUNTERS and
 *         100-character TEST_DATA."]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "diagnostics.h"
#include "interfaces.h"
#include "telemetry.h"

class CommandExecutor {
public:
    CommandExecutor(OutputPort& output, CommandStore& store, Diagnostics& diagnostics,
                    Telemetry& telemetry)
        : output_(output), store_(store), diagnostics_(diagnostics), telemetry_(telemetry) {}

    void begin();  // puts the output in its start state

    // `result` needs room for icd::MAX_RESULT bytes. Returns the length of the result.
    uint8_t execute(const StoredCommand& command, uint8_t* result);

private:
    uint8_t testData(const StoredCommand& command, uint8_t* result);
    uint8_t getStatus(uint8_t* result);
    uint8_t setOutput(const uint8_t* command, uint8_t* result);
    uint8_t getOutput(const uint8_t* command, uint8_t* result);
    uint8_t getFaultCounters(uint8_t* result);
    uint8_t failed(uint8_t resultCode, uint8_t error, uint8_t* result);

    OutputPort&   output_;
    CommandStore& store_;
    Diagnostics&  diagnostics_;
    Telemetry&    telemetry_;
};
