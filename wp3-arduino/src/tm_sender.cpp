// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "tm_sender.h"
#include <string.h>

static_assert(icd::HOUSEKEEPING_SIZE >= icd::MAX_RESULT, "a result must fit in the buffer");

// [OWN] Nothing to send yet.
TmSender::TmSender(Diagnostics& diagnostics)
    : diagnostics_(diagnostics), state_(IDLE), timerRestart_(false), type_(0), msgId_(0),
      length_(0), seq_(0), segmentAttempts_(0), messageAttempts_(0), timerMs_(0), crc_(0) {}

// [ICD 3.5 "calculate the CRC → Hamming-encode the payload → send"]
void TmSender::start(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length) {
    if (length == 0 || length > sizeof(payload_)) return;
    type_ = type;
    msgId_ = msgId;
    length_ = length;
    memcpy(payload_, payload, length);
    crc_ = messageCrc(type, msgId, payload_, length);
    seq_ = icd::SEQ_START;
    segmentAttempts_ = 0;
    messageAttempts_ = 1;
    state_ = SEND;
}

// ==========================================================
// RETRIES
// ==========================================================

// [ICD 3.1 "Stops retrying and starts fault handling"]. A saved result is not lost: the STM32
// can ask for it again [ICD 3.1 "Send RESULT_REQ for the same MSG_ID"].
void TmSender::giveUp() {
    diagnostics_.error(icd::ERR_LINK_TIMEOUT);
    state_ = IDLE;
}

// [ICD 3.1 "ACK for one segment | 250 ms | Resend that segment"]
void TmSender::retrySegment() {
    if (segmentAttempts_ >= icd::MAX_ATTEMPTS) return giveUp();
    state_ = SEND;
}

// [ICD 3.1 "Resend the complete message with the same MSG_ID"]
void TmSender::retryMessage() {
    if (messageAttempts_ >= icd::MAX_ATTEMPTS) return giveUp();
    messageAttempts_++;
    seq_ = icd::SEQ_START;
    segmentAttempts_ = 0;
    state_ = SEND;
}

// ==========================================================
// ANSWERS FROM THE STM32
// ==========================================================

// [ICD 3.3 "TM_ACK | MSG_ID | SEQ | 00 accepted, 01 duplicate"]
void TmSender::onAck(const CanFrame& frame) {
    // Frames of another size or message are ignored [P-20].
    if (!active() || frame.dlc != icd::REPLY_SIZE || frame.data[0] != msgId_) return;
    const uint8_t seq = frame.data[1];
    const uint8_t last = (uint8_t)(frameCount(length_) - 1);

    if (seq == icd::SEQ_MESSAGE) {
        // [ICD 3.3 "TM_ACK with SEQ FE means "complete result checked and saved""]
        // [P-19] Also valid while the ACK of the last segment is missing. In any other
        // position it belongs to an earlier attempt and is ignored.
        if (state_ == WAIT_MESSAGE || (state_ == WAIT_SEGMENT && seq_ == last)) state_ = IDLE;
        return;
    }
    if (state_ != WAIT_SEGMENT || seq != seq_) return;
    if (seq_ == last) {
        moveTo(WAIT_MESSAGE);
        return;
    }
    seq_ = (seq_ == icd::SEQ_START) ? 0 : (uint8_t)(seq_ + 1);
    segmentAttempts_ = 0;
    state_ = SEND;
}

// The table in ICD 3.1, "Which errors may we retry?".
void TmSender::onNack(const CanFrame& frame) {
    if (!active() || state_ == SEND || frame.dlc != icd::REPLY_SIZE || frame.data[0] != msgId_) return;
    const uint8_t seq = frame.data[1];
    const uint8_t error = frame.data[2];
    switch (error) {
        case icd::ERR_CRC:              // [ICD 3.1 "01, 02, 03 | CRC error, Hamming error, wrong sequence | Yes"]
        case icd::ERR_HAMMING:
        case icd::ERR_SEQUENCE:
        case icd::ERR_MESSAGE_TIMEOUT:  // [ICD 3.1 "09, 0B | Message timeout, link timeout | Yes"]
        case icd::ERR_LINK_TIMEOUT:
            break;
        // [P-19] PROVISIONAL. Busy or full: repeat the complete message after 2 s.
        // Why: the ICD says [ICD 3.1 "Yes, after waiting"] and [ICD 3.1 "Only once space is
        // available"], but not how long. 2 s is the ICD limit for a complete message.
        // Codes that the ICD does not list as retryable stop the transfer.
        // Who decides: Jos and Abhi.
        case icd::ERR_BUSY:
        case icd::ERR_STORAGE_FULL:
            moveTo(HOLD);
            return;
        default:                        // includes [ICD 3.1 "No: reconcile first"]
            diagnostics_.error(error);
            state_ = IDLE;
            return;
    }
    if (state_ == HOLD) return;

    // [ICD 3.1 "Retry the segment that the NACK indicates. If its SEQ is FE or FF, restart the
    // message from START."]
    if (seq == icd::SEQ_START && seq_ == icd::SEQ_START && state_ == WAIT_SEGMENT) {
        retrySegment();
    } else if (seq == icd::SEQ_START || seq == icd::SEQ_MESSAGE) {
        retryMessage();
    } else if (state_ == WAIT_SEGMENT && seq == seq_) {
        retrySegment();
    }
    // Any other segment number is not the one being sent: the timeout decides.
}

// ==========================================================
// NEXT FRAME
// ==========================================================

// [ICD 3.1 "ACK for one segment | 250 ms"] and [ICD 3.1 "the final TM_ACK for a complete result | 2 s"]
bool TmSender::poll(uint32_t nowMs, CanFrame& frame) {
    if (timerRestart_) {
        timerRestart_ = false;
        timerMs_ = nowMs;
    }
    if (state_ == WAIT_SEGMENT && nowMs - timerMs_ >= icd::SEGMENT_ACK_MS) retrySegment();
    if ((state_ == WAIT_MESSAGE || state_ == HOLD) && nowMs - timerMs_ >= icd::MESSAGE_ACK_MS) {
        retryMessage();
    }
    if (state_ != SEND) return false;

    if (seq_ == icd::SEQ_START) {
        const uint8_t flags = (type_ == icd::TYPE_DONE) ? icd::FLAGS_COMMAND : icd::FLAGS_DATA;
        frame = makeStart(icd::ID_TM_START, flags, msgId_, length_, crc_);
    } else {
        frame = makeData(icd::ID_TM_DATA, msgId_, seq_, payload_, length_);
    }
    // [P-22] "Resends" counts every frame that is sent again.
    if (segmentAttempts_ > 0 || messageAttempts_ > 1) Diagnostics::add(diagnostics_.resends);
    segmentAttempts_++;
    state_ = WAIT_SEGMENT;
    timerMs_ = nowMs;
    return true;
}
