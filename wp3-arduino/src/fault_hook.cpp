// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "fault_hook.h"
#include "icd.h"

// [OWN] One fault at a time, for a chosen number of frames.
void FaultHook::arm(FaultKind kind, uint8_t seq, uint8_t word, uint16_t mask, uint8_t times) {
    kind_ = kind;
    seq_ = seq;
    word_ = word;
    mask_ = mask;
    remaining_ = times;
}

// [P-10] The digits. All faults hit the first segment, which every message has.
bool FaultHook::armByDigit(char digit) {
    switch (digit) {
        case '1': arm(FAULT_FLIP_BITS, 0, 0, 0x0001, 1); return true;     // one wrong bit [INT "V-05/06/07"]
        case '2': arm(FAULT_FLIP_BITS, 0, 0, 0x0003, 1); return true;     // two wrong bits, same test
        case '3': arm(FAULT_MESSAGE_CRC, 0, 0, 0x0001, 1); return true;   // wrong CRC, same test
        case '4': arm(FAULT_LOSE_SEGMENT, 0, 0, 0, 1); return true;       // [INT "V-03/04"]
        case '5': arm(FAULT_LOSE_ACK, 0, 0, 0, 1); return true;           // [INT "V-03/04"]
        case '6': arm(FAULT_LOSE_ACK_STORED, 0, 0, 0, 1); return true;    // [INT "V-15/16"]
        default: return false;
    }
}

// [OWN] Counts down, so that a retry can succeed after the fault.
bool FaultHook::use() {
    if (remaining_ == 0) return false;
    remaining_--;
    return true;
}

// High byte first, as in the frame. [ICD 3.1 "High byte first"]
static void flip(uint8_t* bytes, uint16_t mask) {
    bytes[0] ^= (uint8_t)(mask >> 8);
    bytes[1] ^= (uint8_t)mask;
}

// [INT "before the receiver decodes it"]
bool FaultHook::onReceive(CanFrame& frame) {
    if (frame.id == icd::ID_TC_START && frame.dlc == icd::START_SIZE && kind_ == FAULT_MESSAGE_CRC) {
        if (use()) flip(&frame.data[icd::START_CRC], mask_);
    }
    if (frame.id == icd::ID_TC_DATA && frame.dlc >= icd::DATA_HEADER && frame.data[1] == seq_) {
        if (kind_ == FAULT_LOSE_SEGMENT && use()) return false;
        const uint8_t at = (uint8_t)(icd::DATA_HEADER + icd::CODEWORD_SIZE * word_);
        if (kind_ == FAULT_FLIP_BITS && at + 1 < frame.dlc && use()) flip(&frame.data[at], mask_);
    }
    return true;
}

// [INT "Suppress selected ACKs/frames independently."]
bool FaultHook::onSend(const CanFrame& frame) {
    if (kind_ == FAULT_LOSE_ACK && frame.id == icd::ID_ACK && frame.data[1] == seq_ && use()) return false;
    if (kind_ == FAULT_LOSE_ACK_STORED && frame.id == icd::ID_ACK_STORED && use()) return false;
    return true;
}
