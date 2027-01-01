// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "../program/wp3_config.h"
#if WP3_USB_TEST
#include "stm32_partner.h"
#include <string.h>

Stm32Partner::Stm32Partner()
    : msgId_(0), events_(0), lastNack_(0), statusSeen_(false), statusRepaired_(0), heartbeatSeen_(false), health_(0),
      lastId_(icd::MSG_ID_NONE), nowMs_(0), step_(IDLE), type_(0), length_(0), startOnly_(false),
      seq_(0), attempts_(0), pieceMs_(0), damagedId_(0), damagedByte_(0), wrongBits_(0), tmNext_(0), inboxCount_(0) {}

// ==========================================================
// SEND A MESSAGE
// ==========================================================

void Stm32Partner::sendMessage(uint8_t type, uint8_t msgId, uint8_t length, bool startOnly) {
    type_ = type;
    msgId_ = msgId;
    length_ = length;
    startOnly_ = startOnly;
    events_ = lastNack_ = 0;
    attempts_ = 0;
    seq_ = icd::SEQ_START;
    sendPiece();
}

void Stm32Partner::sendRequest(uint16_t id, uint8_t msgId) {
    msgId_ = msgId;
    events_ = lastNack_ = 0;
    statusSeen_ = false;
    const uint8_t size = id == icd::ID_RESULT_REQ ? icd::RESULT_REQ_SIZE : icd::STATUS_REQ_SIZE;
    const CanFrame frame = {id, size, {msgId, 0, 0, 0, 0, 0, 0, 0}};
    give(frame);
    step_ = WAIT_ANSWER;
}

// [ICD 3.1 "Send one piece, wait for the answer, then send the next"]
void Stm32Partner::sendPiece() {
    if (seq_ == icd::SEQ_START) {
        give(makeStart(icd::ID_TC_START, type_ == icd::TYPE_TC ? icd::FLAGS_COMMAND : icd::FLAGS_DATA,
                       msgId_, length_, messageCrc(type_, msgId_, payload_, length_)));
    } else {
        give(makeData(icd::ID_TC_DATA, msgId_, seq_, payload_, length_));
    }
    attempts_++;
    pieceMs_ = nowMs_;
    step_ = WAIT_ACK;
}

void Stm32Partner::sendAgain(bool wholeMessage) {
    events_ |= SENT_AGAIN;
    if (attempts_ >= icd::MAX_ATTEMPTS) {
        stop();
        return onNoAnswer();
    }
    if (wholeMessage) {
        seq_ = icd::SEQ_START;
        attempts_ = 0;
    }
    sendPiece();
}

void Stm32Partner::checkTimeouts(uint32_t nowMs) {
    nowMs_ = nowMs;
    const bool silent = startOnly_ && seq_ != icd::SEQ_START;
    // [ICD 3.1 "ACK for one segment | 250 ms"]
    if (step_ == WAIT_ACK && !silent && nowMs - pieceMs_ >= icd::SEGMENT_ACK_MS) return sendAgain(false);
    // [ICD 3.1 "ACK_STORED, or the final TM_ACK for a complete result | 2 s"]
    if (step_ == WAIT_STORED && nowMs - pieceMs_ >= icd::MESSAGE_ACK_MS) sendAgain(true);
}

// ==========================================================
// FRAMES TO AND FROM THE PROGRAM
// ==========================================================

void Stm32Partner::damageNext(uint16_t id, uint8_t byte, uint8_t wrongBits) {
    damagedId_ = id;
    damagedByte_ = byte;
    wrongBits_ = wrongBits;
}

void Stm32Partner::give(const CanFrame& sent) {
    CanFrame frame = sent;
    if (frame.id == damagedId_) {
        frame.data[damagedByte_] ^= wrongBits_;
        damagedId_ = 0;  // only once, so that the next try is good
    }
    onFrame('>', frame);
    if (inboxCount_ < sizeof(inbox_) / sizeof(inbox_[0])) inbox_[inboxCount_++] = frame;
}

bool Stm32Partner::receive(CanFrame& frame) {
    if (inboxCount_ == 0) return false;
    frame = inbox_[0];
    inboxCount_--;
    memmove(inbox_, inbox_ + 1, inboxCount_ * sizeof(CanFrame));
    return true;
}

bool Stm32Partner::send(const CanFrame& frame) {
    // A real STM32 has time for each answer. Here the program waits when the inbox is full.
    if (inboxCount_ > 1) return false;
    onFrame('<', frame);
    switch (frame.id) {
        case icd::ID_ACK:            onAck(frame); break;
        case icd::ID_NACK:           onNack(frame); break;
        case icd::ID_ACK_STORED:     onAckStored(frame); break;
        case icd::ID_HEARTBEAT_NANO: onHeartbeat(frame); break;
        case icd::ID_TM_STATUS:      statusSeen_ = true; statusRepaired_ = frame.data[5]; break;
        case icd::ID_TM_START:       onTelemetryStart(frame); break;
        case icd::ID_TM_DATA:        onTelemetryData(frame); break;
        default: break;  // TC_RESULT: the DONE message that follows has the same code and more
    }
    return true;
}

void Stm32Partner::onAck(const CanFrame& frame) {
    if (step_ != WAIT_ACK || frame.data[0] != msgId_ || frame.data[1] != seq_) return;
    if (frame.data[2] == icd::REPLY_DUPLICATE) events_ |= DUPLICATE_ACK;
    if (seq_ == lastSegment(length_)) {
        step_ = WAIT_STORED;
        pieceMs_ = nowMs_;
        return;
    }
    seq_ = (seq_ == icd::SEQ_START) ? 0 : (uint8_t)(seq_ + 1);
    attempts_ = 0;
    if (!startOnly_) sendPiece();
}

// [ICD 3.1 "Retry the segment that the NACK indicates. If its SEQ is FE or FF, restart the message
// from START."] Only for the codes of [ICD 3.1 "01, 02, 03 | CRC error, Hamming error, wrong
// sequence | Yes"]; the tests need no other retry.
void Stm32Partner::onNack(const CanFrame& frame) {
    if (step_ == IDLE || frame.data[0] != msgId_) return;
    lastNack_ = frame.data[2];
    if (lastNack_ == icd::ERR_CRC || lastNack_ == icd::ERR_HAMMING || lastNack_ == icd::ERR_SEQUENCE) {
        return sendAgain(frame.data[1] >= icd::SEQ_MESSAGE);
    }
    stop();
    onRefused();
}

void Stm32Partner::onAckStored(const CanFrame& frame) {
    onStored();
    if (step_ != WAIT_STORED || frame.data[0] != msgId_) return;
    if (frame.data[2] == icd::REPLY_DUPLICATE) events_ |= STORED_TWICE;
    lastId_ = msgId_;
    step_ = WAIT_ANSWER;
}

void Stm32Partner::onHeartbeat(const CanFrame& frame) {
    heartbeatSeen_ = true;
    health_ = frame.data[0];
    if (step_ == IDLE) lastId_ = frame.data[1];
    // The STM32 has a heartbeat too [ICD 3.1 "a heartbeat every 1 s"].
    const CanFrame answer = {icd::ID_HEARTBEAT_NUCLEO, icd::HEARTBEAT_SIZE, {0, 0xFF, 0, 0, 0, 0, 0, 0}};
    give(answer);
}

// ==========================================================
// TELEMETRY
// ==========================================================

void Stm32Partner::onTelemetryStart(const CanFrame& frame) {
    if (frame.data[icd::START_LENGTH_LOW] > sizeof(tm_)) return;
    memcpy(tmStart_, frame.data, sizeof(tmStart_));
    tmNext_ = 0;
    give(makeReply(icd::ID_TM_ACK, frame.data[icd::START_MSG_ID], icd::SEQ_START, icd::REPLY_NEW));
}

void Stm32Partner::onTelemetryData(const CanFrame& frame) {
    if (frame.data[0] != tmStart_[icd::START_MSG_ID] || frame.data[1] != tmNext_) return;
    const uint8_t place = (uint8_t)(tmNext_ * icd::BYTES_PER_FRAME);
    if (place + icd::BYTES_PER_FRAME > (uint8_t)sizeof(tm_)) return;
    uint16_t corrected = 0;
    if (!readData(frame, &tm_[place], corrected) || corrected != 0) return;
    give(makeReply(icd::ID_TM_ACK, frame.data[0], tmNext_, icd::REPLY_NEW));
    tmNext_++;
    if (tmNext_ < tmStart_[icd::START_TOTAL_FRAMES]) return;

    // [ICD 3.3 "TM_START | 03 | 04 DONE"] and [ICD 3.3 "TM_START | 01 | 05 TM"]
    const uint8_t type = tmStart_[icd::START_FLAGS] == icd::FLAGS_COMMAND ? icd::TYPE_DONE : icd::TYPE_TM;
    const uint16_t crc = ((uint16_t)tmStart_[icd::START_CRC] << 8) | tmStart_[icd::START_CRC + 1];
    if (messageCrc(type, frame.data[0], tm_, tmStart_[icd::START_LENGTH_LOW]) != crc) return;
    give(makeReply(icd::ID_TM_ACK, frame.data[0], icd::SEQ_MESSAGE, icd::REPLY_NEW));
    onTelemetry(type);
}
#endif
