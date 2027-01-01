// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "tc_receiver.h"
#include <string.h>
#include "command_check.h"
#include "wp3_config.h"

// [OWN] No message yet.
TcReceiver::TcReceiver(Diagnostics& diagnostics)
    : diagnostics_(diagnostics), state_(IDLE), type_(0), nextSeq_(0), lastNewDataMs_(0) {
    memset(start_, 0, sizeof(start_));
}

// [ICD 3.3 "NACK | MSG_ID | SEQ it expected | Error code"]
void TcReceiver::nack(uint8_t msgId, uint8_t seq, uint8_t error, Replies& replies) {
    diagnostics_.error(error);
    replies.add(makeReply(icd::ID_NACK, msgId, seq, error));
}

// [ICD 3.3 "TC frames carry commands to the Nano."]
bool TcReceiver::onFrame(const CanFrame& frame, uint32_t nowMs, Replies& replies) {
    if (frame.id == icd::ID_TC_START) onStart(frame, nowMs, replies);
    if (frame.id == icd::ID_TC_DATA) return onData(frame, nowMs, replies);
    return false;
}

// ==========================================================
// START FRAME
// ==========================================================

void TcReceiver::onStart(const CanFrame& frame, uint32_t nowMs, Replies& replies) {
    // ------------------------------------------------------
    // Can we answer at all?
    // ------------------------------------------------------
    if (frame.dlc < icd::DATA_HEADER) return;  // [P-20] no MSG_ID to answer to
    const uint8_t* d = frame.data;
    const uint8_t msgId = d[icd::START_MSG_ID];
    // [ICD 3.2 "FF is reserved for housekeeping"], so it is no valid command ID:
    // [ICD 3.3 "MSG_ID cannot be trusted | Ignore the frame"]
    if (msgId == icd::MSG_ID_HOUSEKEEPING) return;

    // ------------------------------------------------------
    // Field checks: [ICD 3.5 "On CAN, also check VERSION, FLAGS, TOTAL_FRAMES, the frame length
    // and SEQ separately."]
    // ------------------------------------------------------
    if (frame.dlc != icd::START_SIZE) return nack(msgId, icd::SEQ_START, icd::ERR_LENGTH, replies);
    if (d[icd::START_VERSION] != icd::VERSION) {
        return nack(msgId, icd::SEQ_START, icd::ERR_VERSION, replies);
    }
    if (d[icd::START_FLAGS] != icd::FLAGS_COMMAND && d[icd::START_FLAGS] != icd::FLAGS_DATA) {
        return nack(msgId, icd::SEQ_START, icd::ERR_FLAGS, replies);
    }
    // [ICD 3.3 "from 1 to 100"] and [ICD 3.3 "TOTAL_FRAMES must match LENGTH."]
    const uint8_t length = d[icd::START_LENGTH_LOW];
    if (d[icd::START_LENGTH_HIGH] != 0 || length == 0 || length > icd::MAX_PAYLOAD ||
        d[icd::START_TOTAL_FRAMES] != frameCount(length)) {
        return nack(msgId, icd::SEQ_START, icd::ERR_LENGTH, replies);
    }

    // ------------------------------------------------------
    // Another message is still coming in
    // ------------------------------------------------------
    if (state_ == RECEIVING) {
        if (memcmp(start_, d, icd::START_SIZE) != 0) {
            // [P-12] PROVISIONAL. A different START during a message: NACK 07 (busy).
            // Why: the ICD does not describe this case. 07 may be retried
            // [ICD 3.1 "Yes, after waiting"], and the partial message ends by itself after 2 s.
            // Who decides: Jos and Abhi.
            return nack(msgId, icd::SEQ_START, icd::ERR_BUSY, replies);
        }
        if (nextSeq_ == 0) {
            // Our ACK was lost: [ICD 3.3 "Send the ACK again, but do not add the data twice"]
            replies.add(makeReply(icd::ID_ACK, msgId, icd::SEQ_START, icd::REPLY_DUPLICATE));
            return;
        }
        // The same START after data: [ICD 3.1 "restart the message from START"]
    }

    // ------------------------------------------------------
    // Accept
    // ------------------------------------------------------
    memcpy(start_, d, icd::START_SIZE);
    // [ICD 3.3 "FLAGS replaces the UART TYPE field"]
    type_ = (d[icd::START_FLAGS] == icd::FLAGS_COMMAND) ? icd::TYPE_TC : icd::TYPE_TEST_DATA;
    nextSeq_ = 0;  // [ICD 3.3 "Segment number, starting at 00"]
    lastNewDataMs_ = nowMs;
    state_ = RECEIVING;
    // [ICD 3.3 "The STM32 sends TC_START and waits for the ACK with SEQ FF."]
    replies.add(makeReply(icd::ID_ACK, msgId, icd::SEQ_START, icd::REPLY_NEW));
}

// ==========================================================
// DATA FRAME
// ==========================================================

bool TcReceiver::onData(const CanFrame& frame, uint32_t nowMs, Replies& replies) {
    // ------------------------------------------------------
    // Does it belong to a message we know?
    // ------------------------------------------------------
    if (frame.dlc < icd::DATA_HEADER) return false;  // [P-20]
    const uint8_t msgId = frame.data[0];
    const uint8_t seq = frame.data[1];
    if (msgId == icd::MSG_ID_HOUSEKEEPING) return false;  // the same rule as in onStart()

    if (state_ == IDLE || (state_ == COMPLETE && msgId != start_[icd::START_MSG_ID])) {
        // [P-17] PROVISIONAL. Data without a START, for example after a reset of this board:
        // NACK FF 03, which asks for the START.
        // Why: [ICD 3.3 "Unexpected segment number | Reject it"] and
        // [ICD 3.1 "If its SEQ is FE or FF, restart the message from START."]. The ICD does not
        // name this case. Who decides: Jos and Abhi.
        nack(msgId, icd::SEQ_START, icd::ERR_SEQUENCE, replies);
        return false;
    }
    // [ICD 3.3 "MSG_ID cannot be trusted | Ignore the frame; a reply could confirm the wrong message"]
    if (msgId != start_[icd::START_MSG_ID]) return false;

    // ------------------------------------------------------
    // Segment number and size
    // ------------------------------------------------------
    // [P-18] PROVISIONAL. A wrong segment gets code 03. After the last segment no number is
    // expected, so the NACK then says FE.
    // Why: the ICD says [ICD 3.3 "Unexpected segment number | Reject it"] and
    // [ICD 3.3 "Segment repeated with different content | Reject it"], without a code.
    // Who decides: Jos and Abhi.
    const uint8_t expected = (state_ == COMPLETE) ? icd::SEQ_MESSAGE : nextSeq_;
    if (seq > nextSeq_ || seq >= total()) {
        nack(msgId, expected, icd::ERR_SEQUENCE, replies);
        return false;
    }
    // [ICD 3.3 "Original bytes left for the last frame | DLC of that frame"]
    const uint8_t count = bytesInSegment(start_[icd::START_LENGTH_LOW], seq);
    if (frame.dlc != icd::DATA_HEADER + icd::CODEWORD_SIZE * count) {
        nack(msgId, expected, icd::ERR_LENGTH, replies);
        return false;
    }

    // ------------------------------------------------------
    // Hamming: [WP3 "process Hamming codewords as they arrive"]
    // ------------------------------------------------------
    uint8_t decoded[icd::BYTES_PER_FRAME];
    uint16_t corrected = 0;
    if (!readData(frame, decoded, corrected)) {
        // [ICD 3.6 "Reject with error 02 (FEC_UNCORRECTABLE)"]
        nack(msgId, expected, icd::ERR_HAMMING, replies);
        return false;
    }
    // [ICD 3.5 "Correct it and increase the corrected counter"]
    while (corrected--) Diagnostics::add(diagnostics_.correctedCodewords);

    // ------------------------------------------------------
    // Repeated segment
    // ------------------------------------------------------
    uint8_t* place = &payload_[seq * icd::BYTES_PER_FRAME];
    if (seq < nextSeq_) {
        if (memcmp(place, decoded, count) == 0) {
            // [ICD 3.3 "Segment repeated with identical content | Send the ACK again, but do not add
            // the data twice"]
            replies.add(makeReply(icd::ID_ACK, msgId, seq, icd::REPLY_DUPLICATE));
        } else {
            nack(msgId, expected, icd::ERR_SEQUENCE, replies);  // [P-18]
        }
        return false;
    }

    // ------------------------------------------------------
    // New segment
    // ------------------------------------------------------
    memcpy(place, decoded, count);
    nextSeq_++;
    lastNewDataMs_ = nowMs;
    // [P-22] PROVISIONAL. "Accepted segments" counts new DATA segments, not START frames and
    // not repeated ones. Why: the ICD only says [ICD 3.3 "3 | Accepted segments"].
    // Who decides: the team, so that both boards count the same.
    Diagnostics::add(diagnostics_.acceptedSegments);
    // [ICD 3.3 "It sends each TC_DATA frame and waits for the matching ACK."]
    replies.add(makeReply(icd::ID_ACK, msgId, seq, icd::REPLY_NEW));
    if (nextSeq_ < total()) return false;
    return finish(replies);
}

// ==========================================================
// COMPLETE MESSAGE
// ==========================================================

// [ICD 3.5 "decode Hamming → check the CRC → check the command and its parameters"]
bool TcReceiver::finish(Replies& replies) {
    const uint8_t* crcField = &start_[icd::START_CRC];
    const uint16_t sentCrc = ((uint16_t)crcField[0] << 8) | crcField[1];
    uint8_t error = icd::ERR_CRC;
    if (messageCrc(type_, msgId(), payload_, length()) == sentCrc) {
        error = checkCommand(type_, payload_, length());
    }
    if (error != icd::ERR_NONE) {
        // [ICD 3.3 "the complete message has a CRC error. Start again from START."]
        state_ = IDLE;
        nack(msgId(), icd::SEQ_MESSAGE, error, replies);
        return false;
    }
    state_ = COMPLETE;
    return true;
}

// ==========================================================
// TIMEOUT
// ==========================================================

// [ICD 3.1 "2 s without new data | Discard the incomplete message from RAM"]
void TcReceiver::checkTimeout(uint32_t nowMs, Replies& replies) {
    if (state_ != RECEIVING || nowMs - lastNewDataMs_ < icd::RECEIVE_TIMEOUT_MS) return;
    state_ = IDLE;
    if (cfg::NACK_ON_MESSAGE_TIMEOUT) {  // [P-08]
        nack(msgId(), icd::SEQ_MESSAGE, icd::ERR_MESSAGE_TIMEOUT, replies);
    } else {
        diagnostics_.error(icd::ERR_MESSAGE_TIMEOUT);
    }
}
