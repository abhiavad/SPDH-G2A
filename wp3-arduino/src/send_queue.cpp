// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "send_queue.h"
#include <string.h>

// A dropped frame is recovered by the sender's retries: [ICD 3.1 "Resend that segment"]
void SendQueue::add(const CanFrame& frame) {
    if (count_ < cfg::TX_QUEUE_SIZE) frames_[count_++] = frame;
}

void SendQueue::flush(uint32_t nowMs) {
    uint8_t sent = 0;
    while (sent < count_ && can_.send(frames_[sent])) sent++;
    if (sent > 0 || count_ == 0) lastSentMs_ = nowMs;

    if (sent < count_ && nowMs - lastSentMs_ >= icd::SEGMENT_ACK_MS) {
        // [P-14] PROVISIONAL. The bus is blocked for 250 ms: drop the waiting frames.
        // Why: the STM32 has already timed out on them [ICD 3.1 "ACK for one segment | 250 ms"], and
        // a saved command must still be executed. The ICD does not describe this case.
        // Who decides: Abhi.
        count_ = 0;
        lastSentMs_ = nowMs;
        return;
    }
    if (sent == 0) return;
    count_ = (uint8_t)(count_ - sent);
    memmove(frames_, frames_ + sent, count_ * sizeof(CanFrame));
}
