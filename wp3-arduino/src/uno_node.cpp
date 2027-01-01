// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "uno_node.h"

// [OWN] The order follows the class: a module comes after the modules that it uses.
UnoNode::UnoNode(CanPort& can, CommandStore& store, OutputPort& output)
    : can_(can), store_(store), diagnostics_(), receiver_(diagnostics_), sender_(diagnostics_),
      queue_(can), telemetry_(can, store, diagnostics_, receiver_),
      executor_(output, store, diagnostics_, telemetry_), work_(WORK_NONE), nowMs_(0),
      lastHeartbeatMs_(0), lastHousekeepingMs_(0), housekeepingDue_(false) {}

void UnoNode::begin(uint32_t nowMs) {
    nowMs_ = lastHeartbeatMs_ = lastHousekeepingMs_ = nowMs;
    queue_.begin(nowMs);
    telemetry_.begin(nowMs);
    executor_.begin();
    // A command that was saved before the reset is executed now:
    // [ICD 3.4 "Check the record, then execute the command"]. WP4 decides whether there is one.
    work_ = WORK_FETCH;
}

// ==========================================================
// ONE LOOP
// ==========================================================

// [WP3 "implement bounded main-loop work"]: every step below has a limit [P-09].
void UnoNode::poll(uint32_t nowMs) {
    nowMs_ = nowMs;
    telemetry_.update(nowMs);
    queue_.flush(nowMs);

    receiveFrames();
    checkTimeouts();
    sendReports();

    if (queue_.space() > 0) {
        CanFrame frame;
        if (sender_.poll(nowMs, frame)) send(frame);
    }
    queue_.flush(nowMs);

    // [P-21] PROVISIONAL. Saving is slow, so first hand every waiting reply to the CAN driver.
    // Why: the STM32 waits only [ICD 3.1 "ACK for one segment | 250 ms"], and one save may take
    // [WP4 "up to 0.5 s"]. Who decides: Abhi, after measuring the save time.
    if (work_ != WORK_NONE && queue_.empty()) doWork();
}

// [P-09] and [P-21]: receive only while every reply fits in the queue, and not while a command
// is being saved, started or executed: a repeated message would replace that step.
void UnoNode::receiveFrames() {
    for (uint8_t i = 0; i < cfg::MAX_RX_PER_LOOP; i++) {
        if (work_ != WORK_NONE || queue_.space() < cfg::MIN_FREE_PLACES) break;
        CanFrame frame;
        if (!can_.receive(frame)) break;
        handle(frame);
    }
}

// [ICD 3.1 "The rest of a partly received message | 2 s without new data"] and
// [ICD 3.1 "Heartbeat from the other board | 3 s"]
void UnoNode::checkTimeouts() {
    if (queue_.space() >= cfg::MIN_FREE_PLACES) {
        Replies replies;
        replies.count = 0;
        receiver_.checkTimeout(nowMs_, replies);
        for (uint8_t i = 0; i < replies.count; i++) send(replies.frame[i]);
    }
    telemetry_.checkPeer();
}

// [ICD 3.1 "a heartbeat every 1 s and housekeeping every 5 s"]
void UnoNode::sendReports() {
    if (nowMs_ - lastHeartbeatMs_ >= icd::HEARTBEAT_PERIOD_MS && queue_.space() > 0) {
        lastHeartbeatMs_ = nowMs_;
        send(telemetry_.heartbeat());
    }
    if (nowMs_ - lastHousekeepingMs_ >= icd::HOUSEKEEPING_PERIOD_MS) {
        lastHousekeepingMs_ = nowMs_;
        housekeepingDue_ = true;
    }
    // [ICD 3.3 "Periodic housekeeping has the lowest priority. Send it only when no command result
    // is being transferred"]. It also waits while a command comes in or is being handled.
    if (housekeepingDue_ && !sender_.active() && !receiver_.receiving() && work_ == WORK_NONE) {
        housekeepingDue_ = false;
        startHousekeeping();
    }
}

// ==========================================================
// RECEIVED FRAMES
// ==========================================================

// The identifiers under [ICD 3.3 "STM32 → Nano"]. [P-20] PROVISIONAL. A frame with a wrong number
// of bytes is ignored. Why: these frames have no field that can carry an error back, and the ICD
// does not describe the case. Who decides: Jos and Abhi.
void UnoNode::handle(const CanFrame& received) {
    CanFrame frame = received;
#if WP3_FAULT_INJECTION
    if (!faults_.onReceive(frame)) return;
#endif
    switch (frame.id) {
        case icd::ID_TC_START:
        case icd::ID_TC_DATA:
            handleCommandFrame(frame);
            break;
        case icd::ID_STATUS_REQ:
            // [ICD 3.3 "It asks for the recent status and the encoded housekeeping."]
            if (frame.dlc != icd::STATUS_REQ_SIZE) break;
            send(telemetry_.status());
            housekeepingDue_ = true;
            break;
        case icd::ID_RESULT_REQ:
            if (frame.dlc == icd::RESULT_REQ_SIZE) answerResultRequest(frame.data[0]);
            break;
        case icd::ID_TM_ACK:
            sender_.onAck(frame);
            break;
        case icd::ID_TM_NACK:
            sender_.onNack(frame);
            break;
        case icd::ID_HEARTBEAT_NUCLEO:
            if (frame.dlc == icd::HEARTBEAT_SIZE) telemetry_.onPeerHeartbeat();
            break;
        default:  // not a frame for this board
            break;
    }
}

// [ICD 3.3 "The Nano rebuilds the message, checks it, saves it and sends ACK_STORED."]
void UnoNode::handleCommandFrame(const CanFrame& frame) {
    Replies replies;
    replies.count = 0;
    const bool complete = receiver_.onFrame(frame, nowMs_, replies);
    for (uint8_t i = 0; i < replies.count; i++) send(replies.frame[i]);
    if (complete) work_ = WORK_OFFER;
}

// [ICD 3.3 "If it is still processing or does not know the ID, it sends NACK with SEQ FE and code 07
// or 16."]
void UnoNode::answerResultRequest(uint8_t msgId) {
    uint8_t result[icd::MAX_RESULT];
    uint8_t length = 0;
    uint8_t lastSeq = 0;
    uint8_t error = icd::ERR_NONE;
    switch (store_.findResult(msgId, result, length, lastSeq)) {
        case CommandStore::FOUND:
            returnResult(msgId, result, length, lastSeq);
            return;
        case CommandStore::BUSY:
            error = icd::ERR_BUSY;
            break;
        case CommandStore::UNKNOWN:
            error = icd::ERR_UNKNOWN_ID;
            break;
        case CommandStore::UNREADABLE:
            // [P-15] PROVISIONAL. NACK 0D while the storage is damaged. Why: the ICD names only 07
            // and 16 for this request, and neither is true here. Who decides: Jos and Abhi.
            error = icd::ERR_STORAGE;
            break;
    }
    send(makeReply(icd::ID_NACK, msgId, icd::SEQ_MESSAGE, error));
}

// ==========================================================
// STORAGE STEPS: SAVE, START, EXECUTE
// ==========================================================

// [P-21] One step per loop.
void UnoNode::doWork() {
    switch (work_) {
        case WORK_OFFER:   offerCommand(); break;
        case WORK_FETCH:   fetchCommand(); break;
        case WORK_EXECUTE: executeCommand(); break;
        default: break;
    }
}

// WP4 decides: [WP4 "Ask these questions in order. Stop at the first"].
void UnoNode::offerCommand() {
    const uint8_t msgId = receiver_.msgId();
    uint8_t error = icd::ERR_NONE;
    work_ = WORK_NONE;
    switch (store_.offer(receiver_.type(), msgId, receiver_.payload(), receiver_.length(), error)) {
        case CommandStore::STORED_NEW:
            // The previous result is no longer needed: [ICD 3.3 "The Nano keeps its result until it
            // has safely accepted a newer command."]
            sender_.abort();
            // [ICD 3.3 "ACK_STORED | MSG_ID | Last SEQ | 00 newly saved, 01 already saved"]
            send(makeReply(icd::ID_ACK_STORED, msgId, receiver_.lastSeq(), icd::REPLY_NEW));
            work_ = WORK_FETCH;
            break;
        case CommandStore::STORED_DUPLICATE: {
            // [ICD 3.3 "Confirm again and return any saved result. Never repeat a completed action"]
            send(makeReply(icd::ID_ACK_STORED, msgId, receiver_.lastSeq(), icd::REPLY_DUPLICATE));
            uint8_t result[icd::MAX_RESULT];
            uint8_t length = 0;
            uint8_t lastSeq = 0;
            const CommandStore::Lookup found = store_.findResult(msgId, result, length, lastSeq);
            if (found == CommandStore::FOUND) returnResult(msgId, result, length, lastSeq);
            // [P-24] PROVISIONAL. No result yet: the command is not finished. If saving "started"
            // failed the first time, that is tried again here. Why: no file says who tries again.
            // Who decides: Lucho and Abhi.
            if (found == CommandStore::BUSY) work_ = WORK_FETCH;
            break;
        }
        case CommandStore::REFUSED:
            // [ICD 3.4 "Before a command is accepted, report a problem with NACK where appropriate."]
            diagnostics_.error(error);
            send(makeReply(icd::ID_NACK, msgId, icd::SEQ_MESSAGE, error));
            break;
    }
}

// [ARCH "Arduino reads and verifies the stored command again before executing it."]
void UnoNode::fetchCommand() {
    const CommandStore::Pending pending = store_.takePending(command_);
    if (pending == CommandStore::FAULT) diagnostics_.error(icd::ERR_STORAGE);
    work_ = (pending == CommandStore::READY) ? WORK_EXECUTE : WORK_NONE;
}

// [ICD 3.3 "The Nano executes the command and saves the outcome."]
void UnoNode::executeCommand() {
    work_ = WORK_NONE;
    uint8_t result[icd::MAX_RESULT];
    const uint8_t length = executor_.execute(command_, result);
    // [ICD 3.4 "Always save the result before announcing it."]
    if (!store_.saveResult(command_.msgId, result, length)) {
        diagnostics_.error(icd::ERR_STORAGE);
        return;
    }
    returnResult(command_.msgId, result, length, (uint8_t)(frameCount(command_.length) - 1));
}

// ==========================================================
// SENDING
// ==========================================================

// [ICD 3.3 "The Nano sends TC_RESULT, then the full result in TM frames."]
void UnoNode::returnResult(uint8_t msgId, const uint8_t* result, uint8_t length, uint8_t lastSeq) {
    // [ICD 3.3 "TC_RESULT | MSG_ID | Result code | Last SEQ"]
    send(makeReply(icd::ID_TC_RESULT, msgId, result[0], lastSeq));
    // [P-27] PROVISIONAL. A request during the transfer of the same result does not restart it.
    // Why: the ICD does not describe this case. Who decides: Jos and Abhi.
    if (sender_.sendingResult() && sender_.msgId() == msgId) return;
    sender_.start(icd::TYPE_DONE, msgId, result, length);
}

// [ICD 3.3 "always with ID FF"]
void UnoNode::startHousekeeping() {
    uint8_t record[icd::HOUSEKEEPING_SIZE];
    telemetry_.housekeeping(record);
    sender_.start(icd::TYPE_TM, icd::MSG_ID_HOUSEKEEPING, record, sizeof(record));
}

// [OWN] The only way out for a frame, so that a fault can be injected in one place.
void UnoNode::send(const CanFrame& frame) {
#if WP3_FAULT_INJECTION
    if (!faults_.onSend(frame)) return;
#endif
    queue_.add(frame);
}
