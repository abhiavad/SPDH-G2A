#pragma once
#include <stdint.h>
#include <stddef.h>

// Codec: CRC-16 and Hamming (13,8) based on ICD section 3.5
namespace codec {

// poly 0x1021, init 0xFFFF results in: Check: crc16("123456789", 9) == 0x29B1
constexpr uint16_t CRC_INIT = 0xFFFF;

// CRC over one block of bytes
uint16_t crc16(const uint8_t* data, size_t len);

// Continue a CRC. The ICD CRC covers TYPE, MSG_ID, LENGTH(2) and the decoded payload, which are separate pieces
uint16_t crc16_update(uint16_t crc, const uint8_t* data, size_t len);

// Hamming (13,8)
enum class HammingStatus : uint8_t {
    OK,             // no error found
    CORRECTED,      // one flipped bit was found and repaired
    UNCORRECTABLE   // reject: 2 errors, bad syndrome, or unused bits not 0
};

uint16_t hamming_encode(uint8_t data);

HammingStatus hamming_decode(uint16_t word, uint8_t& data);

// Buffer helpers
size_t hamming_encode_buf(const uint8_t* in, size_t n, uint8_t* out);

HammingStatus hamming_decode_buf(const uint8_t* in, size_t n, uint8_t* out, uint16_t& corrected);

} // namespace codec