# Ground station: send one message over UART and read the bytes back.
# New in this version: a menu to choose the message, and prints that show each step.
import sys

import serial

PORT = "loop://"  # pretend port, no hardware. Later: a real one, such as "COM3"
MSG_ID = 0         # message ID, set by hand for now
SHOW_STEPS = True  # set to False to hide the explanation prints

# Fixed values from the ICD (section 3.2 and 3.4)
SOF = b"\x02"     # start of every packet
EOF = b"\x03"     # end of every packet

TYPE_TC = 0x01         # packet type: telecommand
TYPE_TEST_DATA = 0x07  # packet type: test text

CMD_PING = 0x01                # command codes, used inside a telecommand
CMD_GET_STATUS = 0x02
CMD_SET_OUTPUT = 0x03
CMD_GET_OUTPUT = 0x04
CMD_GET_FAULT_COUNTERS = 0x05

OUTPUT_ID = 0x00  # the only output in the demo


def hex_text(data):
    """Turn bytes into readable hex, such as '02 01 00'."""
    return data.hex(" ").upper()


def show(text):
    """Print an explanation line, but only if SHOW_STEPS is True."""
    if SHOW_STEPS:
        print(text)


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
    data_positions = [3, 5, 6, 7, 9, 10, 11, 12]
    for i in range(8):
        bits[data_positions[i]] = (byte >> i) & 1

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


def build_packet(packet_type, msg_id, payload):
    """Build a complete UART packet (ICD section 3.2)."""
    # TYPE (1 byte), MSG_ID (1 byte), LENGTH (2 bytes, high byte first)
    header = bytes([packet_type, msg_id]) + len(payload).to_bytes(2, "big")
    show(f"Header (type, ID, length): {hex_text(header)}")

    # The CRC uses the original payload, before Hamming.
    crc = crc16(header + payload).to_bytes(2, "big")
    show(f"CRC is calculated over:    {hex_text(header + payload)}")
    show(f"CRC result:                {hex_text(crc)}")

    # Hamming-encode the payload, one byte at a time.
    encoded = b""
    for byte in payload:
        codeword = hamming_encode(byte)
        encoded = encoded + codeword
        show(f"Hamming: {byte:02X} becomes {hex_text(codeword)}")

    return SOF + header + encoded + crc + EOF


def choose_message():
    """Ask the operator what to send. Return the packet type and the payload."""
    print("1 = PING")
    print("2 = GET_STATUS")
    print("3 = SET_OUTPUT")
    print("4 = GET_OUTPUT")
    print("5 = GET_FAULT_COUNTERS")
    print("6 = TEST_DATA (your own text)")
    choice = input("What do you want to send? ")

    if choice == "1":
        return TYPE_TC, bytes([CMD_PING])
    if choice == "2":
        return TYPE_TC, bytes([CMD_GET_STATUS])
    if choice == "3":
        state = input("0 = OFF, 1 = ON: ")
        if state != "0" and state != "1":
            sys.exit("The state must be 0 or 1. Nothing was sent.")
        return TYPE_TC, bytes([CMD_SET_OUTPUT, OUTPUT_ID, int(state)])
    if choice == "4":
        return TYPE_TC, bytes([CMD_GET_OUTPUT, OUTPUT_ID])
    if choice == "5":
        return TYPE_TC, bytes([CMD_GET_FAULT_COUNTERS])
    if choice == "6":
        text = input("Text (1 to 100 letters and digits): ")
        if len(text) > 100 or not text.isascii() or not text.isalnum():
            sys.exit("Use 1 to 100 characters: A-Z, a-z, 0-9. Nothing was sent.")
        return TYPE_TEST_DATA, text.encode("ascii")

    sys.exit("Please choose 1 to 6. Nothing was sent.")


# Check our two functions against known answers from the ICD.
print("CRC check:    ", crc16(b"123456789") == 0x29B1)
print("Hamming check:", hamming_encode(0x41) == bytes.fromhex("14 84"))

print()
print("--- 1. Choose ---")
packet_type, payload = choose_message()
show(f"Packet type:      {packet_type:02X}")
show(f"Original payload: {hex_text(payload)}")

print()
print("--- 2. Build ---")
packet = build_packet(packet_type, MSG_ID, payload)
show(f"Complete packet:  {hex_text(packet)}")

print()
print("--- 3. Send and read back ---")
link = serial.serial_for_url(
    PORT,
    baudrate=115200,
    bytesize=serial.EIGHTBITS,
    parity=serial.PARITY_EVEN,
    stopbits=serial.STOPBITS_ONE,
    timeout=1,
)

link.write(packet)
reply = link.read(len(packet))
link.close()

print("Sent:    ", hex_text(packet))
print("Received:", hex_text(reply))
print("Same bytes?", reply == packet)
