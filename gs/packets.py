"""Packets: build a packet to send, and read and check a received one."""
import error_protection
import icd
from logbook import hex_text, reject, show


def build_packet(packet_type, msg_id, payload):
    """Build a complete UART packet (ICD section 3.2)."""
    # TYPE (1 byte), MSG_ID (1 byte), LENGTH (2 bytes, high byte first)
    header = bytes([packet_type, msg_id]) + len(payload).to_bytes(2, "big")
    show(f"Header (type, ID, length): {hex_text(header)}")

    # The CRC uses the original payload, before Hamming.
    crc = error_protection.crc16(header + payload).to_bytes(2, "big")
    show(f"CRC is calculated over:    {hex_text(header + payload)}")
    show(f"CRC result:                {hex_text(crc)}")

    # Hamming-encode the payload, one byte at a time.
    encoded = b""
    for byte in payload:
        codeword = error_protection.hamming_encode(byte)
        encoded = encoded + codeword
        show(f"Hamming: {byte:02X} becomes {hex_text(codeword)}")

    return icd.SOF + header + encoded + crc + icd.EOF


def read_packet(link):
    """Read one packet and split it into fields. Return None if that fails."""
    # raw collects every byte that arrives, so that we can log it.
    raw = b""

    # Wait for the start byte. Anything before it is skipped.
    start = link.read(1)
    while start != icd.SOF:
        if start == b"":
            return reject("?", raw, "no start byte arrived in time")
        show(f"Skipped {hex_text(start)}, because it is not a start byte")
        raw = raw + start
        start = link.read(1)
    raw = raw + start
    show(f"Start byte found:  {hex_text(start)}")

    # The next 4 bytes are always TYPE, MSG_ID and LENGTH.
    header = link.read(4)
    raw = raw + header
    if len(header) < 4:
        return reject("?", raw, "the packet stopped inside the header")
    length = int.from_bytes(header[2:4], "big")
    show(f"Header:            {hex_text(header)}, so the length is {length}")
    if length > icd.MAX_LENGTH:
        return reject(header[1], raw, f"the length is {length}, but the maximum is {icd.MAX_LENGTH}")

    # The length tells us how many bytes are still to come.
    remaining = 2 * length + 3
    rest = link.read(remaining)
    raw = raw + rest
    show(f"Still to read:     2 x {length} + 3 = {remaining} bytes, got {len(rest)}")
    if len(rest) < remaining:
        return reject(header[1], raw, f"the packet stopped {remaining - len(rest)} bytes too early")

    # Cut the rest into payload, CRC (2 bytes) and end byte (1 byte).
    encoded = rest[:-3]
    crc = rest[-3:-1]
    end = rest[-1:]
    show(f"Encoded payload:   {hex_text(encoded)}")
    show(f"CRC:               {hex_text(crc)}")
    show(f"End byte:          {hex_text(end)}")
    if end != icd.EOF:
        return reject(header[1], raw, f"the last byte is {hex_text(end)}, not the end byte 03")

    return header, encoded, crc


def check_packet(header, encoded, crc):
    """Repair the payload and check the CRC. Return the payload, or None."""
    raw = icd.SOF + header + encoded + crc + icd.EOF  # only needed for the log

    # Decode 2 bytes at a time.
    payload = b""
    for i in range(0, len(encoded), 2):
        byte = error_protection.hamming_decode(encoded[i:i + 2])
        if byte is None:
            return reject(header[1], raw, f"Hamming cannot repair {hex_text(encoded[i:i + 2])}")
        payload = payload + bytes([byte])

    # Calculate the CRC ourselves and compare it with the one we received.
    our_crc = error_protection.crc16(header + payload).to_bytes(2, "big")
    show(f"CRC received: {hex_text(crc)}, CRC calculated: {hex_text(our_crc)}")
    if our_crc != crc:
        return reject(header[1], raw, f"CRC received {hex_text(crc)}, but calculated {hex_text(our_crc)}")

    return payload
