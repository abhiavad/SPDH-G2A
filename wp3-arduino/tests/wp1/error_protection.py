"""Error protection: Hamming repairs flipped bits, the CRC checks the whole message."""
from logbook import hex_text, show

# Where the 8 data bits sit in a Hamming codeword (ICD section 3.5)
DATA_POSITIONS = [3, 5, 6, 7, 9, 10, 11, 12]


def crc16(data):
    """Return the CRC-16/CCITT-FALSE checksum of some bytes (ICD section 3.5)."""
    crc = 0xFFFF
    for byte in data:
        crc = crc ^ (byte << 8)
        for _ in range(8):
            if crc & 0x8000:
                crc = (crc << 1) ^ 0x1021
            else:
                crc = crc << 1
            crc = crc & 0xFFFF
    return crc


def hamming_encode(byte):
    """Turn 1 payload byte into 2 protected bytes (ICD section 3.5)."""
    # One slot per position. The ICD counts from 1, so slot 0 stays unused.
    bits = [0] * 14

    # Place the 8 data bits, starting with bit 0.
    for i in range(8):
        bits[DATA_POSITIONS[i]] = (byte >> i) & 1

    # Each check bit makes the number of 1s in its group even.
    bits[1] = bits[3] ^ bits[5] ^ bits[7] ^ bits[9] ^ bits[11]
    bits[2] = bits[3] ^ bits[6] ^ bits[7] ^ bits[10] ^ bits[11]
    bits[4] = bits[5] ^ bits[6] ^ bits[7] ^ bits[12]
    bits[8] = bits[9] ^ bits[10] ^ bits[11] ^ bits[12]
    bits[13] = sum(bits) % 2

    # Join the 13 bits into one number, then split it into 2 bytes.
    word = 0
    for position in range(1, 14):
        word = word | (bits[position] << (position - 1))
    return word.to_bytes(2, "big")


def hamming_decode(codeword):
    """Turn 2 received bytes back into 1 payload byte. Return None if that fails."""
    word = int.from_bytes(codeword, "big")
    if word >> 13 != 0:
        show(f"Hamming: {hex_text(codeword)} uses bits that must be zero")
        return None

    # Unpack the number into one slot per position. Slot 0 stays unused.
    bits = [0] * 14
    for position in range(1, 14):
        bits[position] = (word >> (position - 1)) & 1

    # Repeat the four checks. Adding up the ones that fail gives the position.
    wrong_position = 0
    for check in [1, 2, 4, 8]:
        ones = 0
        for position in range(1, 13):
            if position & check:
                ones = ones + bits[position]
        if ones % 2 == 1:
            wrong_position = wrong_position + check

    # The total number of 1s tells us if one bit flipped (odd) or two (even).
    total_is_odd = sum(bits) % 2 == 1

    if wrong_position == 0 and not total_is_odd:
        result = "no error"
    elif total_is_odd and wrong_position <= 12:
        if wrong_position == 0:
            wrong_position = 13  # only the overall check bit itself is wrong
        bits[wrong_position] = 1 - bits[wrong_position]
        result = f"position {wrong_position} was wrong and is repaired"
    else:
        show(f"Hamming: {hex_text(codeword)} has more than one wrong bit")
        return None

    # Collect the 8 data bits again.
    byte = 0
    for i in range(8):
        byte = byte | (bits[DATA_POSITIONS[i]] << i)
    show(f"Hamming: {hex_text(codeword)} becomes {byte:02X}, {result}")
    return byte
