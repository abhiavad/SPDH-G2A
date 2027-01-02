// FDIR: look at what was saved and decide what to do next.
// The communication code calls these functions and sends the answer.
#pragma once
#include "storage.h"

// NODE_NANO is the Arduino board. The team uses an Uno now, with the same processor.
enum Node { NODE_STM32, NODE_NANO };

// What the board must do after a restart. Answer of recover().
enum Action {
    ACTION_STOP,           // memory is damaged or not provisioned: execute nothing
    ACTION_WAIT,           // no command yet
    ACTION_START,          // STORED: retrieve the command and start it
    ACTION_RUN_AGAIN,      // Nano, PROCESSING: do the same command again
    ACTION_ASK_NANO,       // STM32, PROCESSING: ask the Nano for the result, same ID
    ACTION_REPORT_RESULT   // finished: the saved result is available
};

// Answer of accept().
// ack = true:  send ACK_STORED, code is 0x00 (new) or 0x01 (duplicate).
// ack = false: send NACK, code is the error code.
struct Answer {
    bool ack;
    uint8_t code;
};

// The five counters of GET_FAULT_COUNTERS.
// Only "resets" survives a restart. The communication code adds to
// resends, faultyMessages and fecCorrected itself.
struct Counters {
    uint32_t resets;
    uint32_t resends;
    uint32_t faultyMessages;
    uint32_t fecCorrected;
    uint32_t storageErrors;
};

// Functions that return a uint8_t return an ICD error code. ERR_NONE means it worked.
class Fdir {
public:
    Fdir(Memory& memory, Node node);

    // Bench only: wipe everything and write the first EMPTY record.
    // Call recover() first. Refused while a command is not finished.
    bool provision();

    // Call both once at every start.
    Action recover();
    bool recordReset();

    // A command arrived.
    Answer accept(uint8_t id, uint8_t type, const uint8_t* payload, uint8_t length);

    // Read the command again from memory and check it, just before using it.
    uint8_t retrieve(uint8_t id, Record& command);

    // Save "I started". If this fails, do not execute.
    uint8_t markProcessing(uint8_t id);

    // STM32: call before sending the last CAN frame. If this fails, do not send it.
    uint8_t markFinalTxPossible(uint8_t id);

    // Save the result (the decoded DONE payload).
    // The same result again is fine. A different one gives ERR_ID_CONFLICT.
    uint8_t complete(uint8_t id, const uint8_t* result, uint8_t length);

    // STM32: the Nano is silent and all retries are used. Saves result 0x03 or 0x04.
    uint8_t giveUp(uint8_t id, bool lastFrameMaybeQueued);

    // Bench only: save what really happened after an uncertain result (0x04).
    uint8_t reconcile(uint8_t id, const uint8_t* result, uint8_t length);

    // "result" must have room for MAX_RESULT bytes.
    uint8_t getResult(uint8_t id, uint8_t* result, uint8_t& length);

    // The ID of the saved command, also after a restart. NO_ID if there is none.
    uint8_t lastId();

    Counters counters;

private:
    bool save(Record& next);
    bool saveCounter(uint8_t slot, uint32_t count);
    uint8_t checkId(uint8_t id);
    uint8_t saveResult(const uint8_t* result, uint8_t length);
    bool isFinished();
    bool isUncertain();
    bool isBusy();

    Memory& memory;
    Node node;
    bool memoryOk;       // false: refuse everything
    uint8_t activeSlot;  // the slot that holds the current truth
    Record record;       // copy in RAM of that slot
};
