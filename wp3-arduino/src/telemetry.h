/*
 * telemetry.h: the state of this board, and the three reports about it.
 *
 * Responsibilities
 *   - watch the heartbeat of the STM32
 *   - work out health, status flags and time since start-up, in one place for all reports
 *   - build the heartbeat, TM_STATUS and the housekeeping record
 * Not here
 *   - when a report is sent: uno_node decides
 *   - the health rule itself: wp3_config.h [P-06]
 *
 * Source: [WP3 "Send periodic heartbeat and diagnostics"]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "diagnostics.h"
#include "interfaces.h"
#include "tc_receiver.h"

class Telemetry {
public:
    Telemetry(CanPort& can, CommandStore& store, Diagnostics& diagnostics, const TcReceiver& receiver);

    void begin(uint32_t nowMs);
    void update(uint32_t nowMs) { nowMs_ = nowMs; }  // once per loop, before anything else

    // The other board
    void onPeerHeartbeat();
    void checkPeer();

    // This board
    uint8_t  health();
    uint8_t  flags();
    uint16_t uptimeSeconds() const;

    // Reports
    CanFrame heartbeat();
    CanFrame status();
    void housekeeping(uint8_t* record);  // writes icd::HOUSEKEEPING_SIZE bytes

private:
    CanPort&          can_;
    CommandStore&     store_;
    Diagnostics&      diagnostics_;
    const TcReceiver& receiver_;
    uint32_t nowMs_;
    uint32_t startMs_;
    uint32_t lastPeerMs_;
    bool     peerMissing_;
};
