#include "codec.h"

namespace codec {

// ---------- CRC-16/CCITT-FALSE ----------

uint16_t crc16_update(uint16_t crc, const uint8_t* data, size_t len)
{

    for (size_t i = 0; i < len; i++){
        crc ^= (uint16_t)data[i] << 8;
        for (int bit = 0; bit < 8; bit++){
            if (crc & 0x8000){
                crc = (crc << 1) ^ 0x1021;
            }
            else {
                crc = crc << 1;
            }
        }
    }

    return crc;
}

uint16_t crc16(const uint8_t* data, size_t len)
{
    return crc16_update(CRC_INIT, data, len);
}

// ---------- Hamming (13,8) ----------

static const uint8_t DATA_POS[8] = {3, 5, 6, 7, 9, 10, 11, 12};
static const uint8_t CHECK_GROUP_1[5] = {3, 5, 7, 9, 11};
static const uint8_t CHECK_GROUP_2[5] = {3, 6, 7,10, 11};
static const uint8_t CHECK_GROUP_4[4] = {5, 6, 7, 12};
static const uint8_t CHECK_GROUP_8[4] = {9, 10, 11, 12};

// ---------- Bit position helper ----------

static bool bit_at(uint16_t word, int position){
    if (word & (0x0001 << (position - 1))){
        return true;
    }
    else{
        return false;
    }
}

static bool group_parity(uint16_t word, const uint8_t* CHECK_GROUP, size_t n){
    int count = 0;
    for (size_t i = 0; i < n; i++){
        if (bit_at(word, CHECK_GROUP[i])){
            count++;
        }
    }
    return (count % 2) == 1; 
}

static bool parity(uint16_t word, size_t n){
    int count = 0;
    for (size_t i = 1; i <= n; i++){
        if (bit_at(word, i)){
            count++;
        }
    }
    return (count % 2) == 1;
}

uint16_t hamming_encode(uint8_t data){

    uint16_t ham_word = 0x0000; 

    for (int i = 0; i < 8; i++){
        if (data & (1 << i)){
            ham_word = ham_word | (0x0001 << (DATA_POS[i]-1));
        }
        
    }

    if (group_parity(ham_word, CHECK_GROUP_1, sizeof(CHECK_GROUP_1))){
        ham_word = ham_word | 0x0001;
    }
    if (group_parity(ham_word, CHECK_GROUP_2, sizeof(CHECK_GROUP_2))){
        ham_word = ham_word | 0x0002;
    }
    if (group_parity(ham_word, CHECK_GROUP_4, sizeof(CHECK_GROUP_4))){
        ham_word = ham_word | 0x0008;
    }
    if (group_parity(ham_word, CHECK_GROUP_8, sizeof(CHECK_GROUP_8))){
        ham_word = ham_word | 0x0080;
    }

    if (parity(ham_word, 13)){
        ham_word = ham_word | 0x1000;
    }

    return ham_word;
}

HammingStatus hamming_decode(uint16_t word, uint8_t& data)
{
    if (word & 0xE000) {
        return HammingStatus::UNCORRECTABLE;
    }

    int S = 0;
    for (int pos = 1; pos <= 12; pos++) {
        if (bit_at(word, pos)) {
            S = S ^ pos;
        }
    }

    bool P = parity(word, 13);

    HammingStatus status;

    if (!P) {
        if (S == 0) {
            status = HammingStatus::OK;
        } else {
            return HammingStatus::UNCORRECTABLE;
        }
    } else {
        if (S == 0) {
            status = HammingStatus::CORRECTED;
        } else if (S <= 12) {
            word = word ^ (1 << (S - 1));
            status = HammingStatus::CORRECTED;
        } else {
            return HammingStatus::UNCORRECTABLE;
        }
    }

    data = 0;
    for (int i = 0; i < 8; i++) {
        if (bit_at(word, DATA_POS[i])) {
            data = data | (1 << i);
        }
    }

    return status;
}


// ---------- Buffer helpers ----------

size_t hamming_encode_buf(const uint8_t* in, size_t n, uint8_t* out)
{
    for (size_t i = 0; i < n; i++) {
        uint16_t word = hamming_encode(in[i]);
        out[2 * i]     = (uint8_t)(word >> 8);     // high byte first
        out[2 * i + 1] = (uint8_t)(word & 0xFF);   // then low byte
    }
    return 2 * n;
}

HammingStatus hamming_decode_buf(const uint8_t* in, size_t n, uint8_t* out, uint16_t& corrected)
{
    for (size_t i = 0; i < n; i++) {
        uint16_t word = (uint16_t)((in[2 * i] << 8) | in[2 * i + 1]);
        HammingStatus status = hamming_decode(word, out[i]);

        if (status == HammingStatus::UNCORRECTABLE) {
            return HammingStatus::UNCORRECTABLE;
        }
        if (status == HammingStatus::CORRECTED) {
            corrected++;
        }
    }
    return HammingStatus::OK;
}

} // namespace codec