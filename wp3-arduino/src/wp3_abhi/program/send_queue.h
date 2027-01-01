/*
 * send_queue.h: frames that wait until the CAN driver takes them.
 *
 * Responsibilities
 *   - keep the order of the frames
 *   - never block the program: drop everything when the bus is stuck [P-14]
 * Not here
 *   - retries: the timeouts of the ICD recover a dropped frame
 *
 * [OWN] The queue is a fixed array: [WP3 "Keep RAM use bounded: prefer fixed-size buffers"].
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "interfaces.h"
#include "wp3_config.h"

class SendQueue {
public:
    explicit SendQueue(CanPort& can) : can_(can), count_(0), lastSentMs_(0) {}

    void begin(uint32_t nowMs) { lastSentMs_ = nowMs; }
    void add(const CanFrame& frame);  // a full queue drops the frame
    void flush(uint32_t nowMs);       // hand over as many frames as the driver takes

    uint8_t space() const { return (uint8_t)(cfg::TX_QUEUE_SIZE - count_); }
    bool empty() const { return count_ == 0; }

private:
    CanPort& can_;
    CanFrame frames_[cfg::TX_QUEUE_SIZE];
    uint8_t  count_;
    uint32_t lastSentMs_;
};
