/*
 * wp4_store.h: CommandStore with Lucho's WP4 code.
 *
 * Responsibilities
 *   - translate the calls of uno_node into calls of Lucho's Fdir, in the order of
 *     [WP4-README "How a board uses it"]
 *   - remember the ID and last segment of the saved command, for the replies
 * Not here
 *   - any decision to accept, refuse, repeat or stop: Lucho's Fdir makes all of them
 *   - preparing the memory: a person does that once with bringup/storage_check
 *     [WP4 "Written on purpose by a person, never automatically"]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include "interfaces.h"
#include "wp4/fdir.h"

class Wp4Store : public CommandStore {
public:
    explicit Wp4Store(Memory& memory);

    // Call once at every start, before UnoNode::begin().
    // False = damaged or not prepared. Every command is then refused with NACK 0D
    // [WP4 "Is my memory damaged? | Refuse: 0x0D"].
    bool begin();

    Decision offer(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length,
                   uint8_t& error) override;
    Pending  takePending(StoredCommand& command) override;
    bool     saveResult(uint8_t msgId, const uint8_t* result, uint8_t length) override;
    Lookup   findResult(uint8_t msgId, uint8_t* result, uint8_t& length, uint8_t& lastSeq) override;

    uint8_t  lastMsgId() override { return msgId_; }
    uint16_t pendingRecords() override;
    uint32_t resetCount() override { return fdir_.counters.resets; }
    uint32_t storageErrors() override { return fdir_.counters.storageErrors; }
    bool     damaged() override;

private:
    uint8_t load(StoredCommand* command);  // returns Lucho's error code
    uint8_t markStarted();                 // the same

    Fdir    fdir_;
    uint8_t msgId_;    // the command that WP4 holds, FF if none
    uint8_t lastSeq_;  // last segment of that command, needed for TC_RESULT
    bool    pending_;  // saved, but not executed since this start
};
