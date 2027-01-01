// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "can_frame.h"
#include "../../wp2_jos/codec.h"

// ==========================================================
// BYTE ORDER
// ==========================================================

// [ICD 3.1 "High byte first: 100 is sent as 00 64"]. Byte by byte, because of
// [ICD 3.1 "Do not copy a C/C++ structure directly into a packet"].
void put16(uint8_t* out, uint16_t value) {
    out[0] = (uint8_t)(value >> 8);
    out[1] = (uint8_t)value;
}

// ==========================================================
// SEGMENTS
// ==========================================================

// [ICD 3.3 "Number of DATA frames: L ÷ 3, rounded up"]
uint8_t frameCount(uint8_t length) {
    return (uint8_t)((length + icd::BYTES_PER_FRAME - 1) / icd::BYTES_PER_FRAME);
}

// [ICD 3.3 "Segment number, starting at 00"]
uint8_t lastSegment(uint8_t length) { return (uint8_t)(frameCount(length) - 1); }

// [ICD 3.3 "The last one may be shorter; we add no padding."]
uint8_t bytesInSegment(uint8_t length, uint8_t seq) {
    const uint8_t left = (uint8_t)(length - seq * icd::BYTES_PER_FRAME);
    return left < icd::BYTES_PER_FRAME ? left : icd::BYTES_PER_FRAME;
}

// ==========================================================
// FRAMES
// ==========================================================

// [ICD 3.3 "All replies have three bytes"]
CanFrame makeReply(uint16_t id, uint8_t b0, uint8_t b1, uint8_t b2) {
    CanFrame frame = {id, icd::REPLY_SIZE, {b0, b1, b2, 0, 0, 0, 0, 0}};
    return frame;
}

// [ICD 3.3 "START frames: TC_START (0x100) and TM_START (0x212)"]
CanFrame makeStart(uint16_t id, uint8_t flags, uint8_t msgId, uint8_t length, uint16_t crc) {
    CanFrame frame = {id, icd::START_SIZE,
                      {icd::VERSION, msgId, flags, 0, length, frameCount(length), 0, 0}};
    put16(&frame.data[icd::START_CRC], crc);
    return frame;
}

// [ICD 3.3 "1, 2 or 3 Hamming codewords of 2 bytes each, high byte first"]
CanFrame makeData(uint16_t id, uint8_t msgId, uint8_t seq, const uint8_t* payload, uint8_t length) {
    const uint8_t count = bytesInSegment(length, seq);
    CanFrame frame = {id, (uint8_t)(icd::DATA_HEADER + icd::CODEWORD_SIZE * count),
                      {msgId, seq, 0, 0, 0, 0, 0, 0}};
    codec::hamming_encode_buf(&payload[seq * icd::BYTES_PER_FRAME], count, &frame.data[icd::DATA_HEADER]);
    return frame;
}

// [WP2-CODE codec.h "UNCORRECTABLE   // reject: 2 errors, bad syndrome, or unused bits not 0"]
bool readData(const CanFrame& frame, uint8_t* bytes, uint16_t& corrected) {
    const uint8_t count = (uint8_t)((frame.dlc - icd::DATA_HEADER) / icd::CODEWORD_SIZE);
    return codec::hamming_decode_buf(&frame.data[icd::DATA_HEADER], count, bytes, corrected) !=
           codec::HammingStatus::UNCORRECTABLE;
}

// The table under [ICD 3.3 "STM32 → Nano"]. The sizes of TC_START and TC_DATA depend on their content:
// tc_receiver checks those, and can answer.
bool rightSize(const CanFrame& frame) {
    switch (frame.id) {
        case icd::ID_STATUS_REQ:       return frame.dlc == icd::STATUS_REQ_SIZE;
        case icd::ID_RESULT_REQ:       return frame.dlc == icd::RESULT_REQ_SIZE;
        case icd::ID_TM_ACK:
        case icd::ID_TM_NACK:          return frame.dlc == icd::REPLY_SIZE;
        case icd::ID_HEARTBEAT_NUCLEO: return frame.dlc == icd::HEARTBEAT_SIZE;
        default:                       return true;
    }
}

// [ICD 3.5 "TYPE (1), MSG_ID (1), LENGTH (2, high byte first), original decoded payload"]. In
// pieces: [WP2-CODE codec.h "Continue a CRC."]
uint16_t messageCrc(uint8_t type, uint8_t msgId, const uint8_t* payload, uint8_t length) {
    const uint8_t header[4] = {type, msgId, 0, length};  // [ICD 3.1 "100 original bytes per message"]
    return codec::crc16_update(codec::crc16(header, sizeof(header)), payload, length);
}
