/*
 * uno_node.h: the order of work. Connects all modules; contains no byte layouts.
 *
 * One loop:
 *   receive -> tc_receiver -> WP4 storage -> command_executor -> WP4 storage -> tm_sender
 *   and in between: telemetry, send_queue
 *
 * Responsibilities
 *   - give each received frame to the right module
 *   - take a message through save, start, execute, save result, announce
 *   - send the periodic reports
 *   - do a limited amount of work per poll(), with at most one slow storage step
 *     [WP3 "implement bounded main-loop work and test recovery after reset"]
 *
 * [OWN] The program runs in one loop without interrupts.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "command_executor.h"
#include "fault_hook.h"
#include "interfaces.h"
#include "send_queue.h"
#include "tc_receiver.h"
#include "telemetry.h"
#include "tm_sender.h"
#include "wp3_config.h"

class UnoNode {
public:
    UnoNode(CanPort& can, CommandStore& store, OutputPort& output, ProblemLog& log);

    void begin(uint32_t nowMs);  // call once after start-up; also starts reset recovery
    void poll(uint32_t nowMs);   // nowMs: milliseconds since start-up

    const Diagnostics& diagnostics() const { return diagnostics_; }  // for the totals on the Serial Monitor

#if WP3_FAULT_INJECTION
    FaultHook& faults() { return faults_; }
#endif

private:
    // [P-21] One storage step per poll. Nothing is received until the work is done.
    enum Work : uint8_t { WORK_NONE, WORK_OFFER, WORK_FETCH, WORK_EXECUTE };

    // Steps of poll()
    void receiveFrames();
    void checkTimeouts();
    void sendReports();
    void doWork();

    // Received frames
    void handle(const CanFrame& received);
    void handleCommandFrame(const CanFrame& frame);
    void answerResultRequest(uint8_t msgId);
    void reportProblem(const CanFrame& frame, const Replies& replies, bool repaired);

    // Storage steps
    void offerCommand();
    void fetchCommand();
    void executeCommand();

    void returnResult(uint8_t msgId, const uint8_t* result, uint8_t length, uint8_t lastSeq);
    void startHousekeeping();
    void refuse(uint8_t msgId, uint8_t error);
    void send(const CanFrame& frame);

    // Connections
    CanPort&        can_;
    CommandStore&   store_;
    ProblemLog&     log_;

    // Modules, in the order in which they need each other
    Diagnostics     diagnostics_;
    TcReceiver      receiver_;
    TmSender        sender_;
    SendQueue       queue_;
    Telemetry       telemetry_;
    CommandExecutor executor_;
#if WP3_FAULT_INJECTION
    FaultHook       faults_;
#endif

    // State
    Work            work_;
    Record          command_;
    uint32_t        nowMs_;
    uint32_t        lastHeartbeatMs_;
    uint32_t        lastHousekeepingMs_;
    bool            housekeepingDue_;
};
