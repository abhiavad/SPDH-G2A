// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "telemetry.h"
#include "../../wp4_lucho/storage.h"

Telemetry::Telemetry(CanPort& can, CommandStore& store, Diagnostics& diagnostics,
                     const TcReceiver& receiver)
    : can_(can), store_(store), diagnostics_(diagnostics), receiver_(receiver),
      nowMs_(0), startMs_(0), lastPeerMs_(0), peerMissing_(false) {}

// The 3 s for the first heartbeat of the STM32 start here.
// [ICD 3.1 "Heartbeat from the other board | 3 s"]
void Telemetry::begin(uint32_t nowMs) { nowMs_ = startMs_ = lastPeerMs_ = nowMs; }

// ==========================================================
// THE OTHER BOARD
// ==========================================================

// [ICD 3.3 "0x300 | HEARTBEAT_NUCLEO | 4 | STM32 is alive"]
void Telemetry::onPeerHeartbeat() {
    lastPeerMs_ = nowMs_;
    peerMissing_ = false;
}

// [ICD 3.1 "Heartbeat from the other board | 3 s | Report a missing heartbeat"], once per outage
void Telemetry::checkPeer() {
    if (peerMissing_ || nowMs_ - lastPeerMs_ < icd::PEER_HEARTBEAT_MS) return;
    peerMissing_ = true;
    diagnostics_.error(icd::ERR_HEARTBEAT);
}

// ==========================================================
// THIS BOARD
// ==========================================================

// [P-06] Error: the storage is damaged. Degraded: CAN reports an error, or the STM32 is silent.
// Why: the ICD gives the values [ICD 3.3 "Health: 00 healthy, 01 degraded, 02 error"] but not when
// to use them.
uint8_t Telemetry::health() {
    if (store_.damaged()) return icd::HEALTH_ERROR;
    if (can_.hasError() || peerMissing_) return icd::HEALTH_DEGRADED;
    return icd::HEALTH_HEALTHY;
}

// [ICD 3.3 "bit 0 = ready, bit 1 = receiving a message, bit 2 = IMU available, bit 3 = CAN error,
// bit 4 = previous reset"]
uint8_t Telemetry::flags() {
    // [P-25] "Ready" is always set while the program runs.
    // Why: the ICD does not say when a board is not ready.
    uint8_t value = icd::FLAG_READY;
    if (receiver_.receiving()) value |= icd::FLAG_RECEIVING;
    // [P-26] "CAN error" means that the last frame could not be sent.
    // Why: the ICD does not define it.
    if (can_.hasError()) value |= icd::FLAG_CAN_ERROR;
    // [P-16] WP4 counts every start, also the first one, so this flag is always
    // set once the memory is prepared. [WP4-CODE fdir.cpp "if (found) counters.resets = count + 1;"]
    if (store_.counters().resets > 0) value |= icd::FLAG_PREVIOUS_RESET;
    return value;
}

// [ICD 3.3 "Seconds since start-up; returns to 0 after 65535"]
uint16_t Telemetry::uptimeSeconds() const { return (uint16_t)((nowMs_ - startMs_) / 1000); }

// ==========================================================
// REPORTS
// ==========================================================

// [ICD 3.3 "Heartbeat (0x300 and 0x301)"]
CanFrame Telemetry::heartbeat() {
    CanFrame frame = {icd::ID_HEARTBEAT_NANO, icd::HEARTBEAT_SIZE,
                      {health(), store_.lastMsgId(), 0, 0, 0, 0, 0, 0}};
    put16(&frame.data[2], uptimeSeconds());
    return frame;
}

// [ICD 3.3 "TM_STATUS (0x210)"]: the bytes in the order of that table.
CanFrame Telemetry::status() {
    const CanFrame frame = {icd::ID_TM_STATUS, icd::STATUS_SIZE,
        {health(), flags(), diagnostics_.lastError,
         Diagnostics::toByte(diagnostics_.acceptedSegments),
         Diagnostics::toByte(diagnostics_.crcErrors),
         Diagnostics::toByte(store_.counters().fecCorrected),
         can_.transmitErrors(), can_.receiveErrors()}};
    return frame;
}

// [ICD 3.4 "Housekeeping record (27 bytes)"]: the positions are the first column of that table.
// putNumber() is Lucho's: [WP4-CODE storage.h "Split a number into 4 bytes (high byte first)"]
void Telemetry::housekeeping(uint8_t* r) {
    const Counters& counters = store_.counters();
    r[0] = icd::NODE_NANO;
    r[1] = health();
    r[2] = diagnostics_.lastError;
    putNumber(&r[3], counters.resets);
    putNumber(&r[7], counters.resends);
    putNumber(&r[11], counters.faultyMessages);
    putNumber(&r[15], counters.fecCorrected);
    putNumber(&r[19], counters.storageErrors);
    put16(&r[23], store_.pendingRecords());
    r[25] = can_.transmitErrors();
    r[26] = can_.receiveErrors();
}
