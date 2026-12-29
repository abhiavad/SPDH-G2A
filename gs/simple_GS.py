# Ground station: send one message over UART and read the bytes back.
# New in this version: every message is saved in a log file.
import os
import sys
from datetime import datetime

import serial

PORT = "loop://"  # pretend port, no hardware. Later: a real one, such as "COM3"
MSG_ID = 0         # message ID, set by hand for now
LOG_FILE = "gs_log.csv"  # created in the folder where you run the script
SHOW_STEPS = True  # set to False to hide the explanation prints

# Fixed values from the ICD (section 3.2 and 3.4)
SOF = b"\x02"     # start of every packet
EOF = b"\x03"     # end of every packet

TYPE_TC = 0x01         # packet type: telecommand
TYPE_ACK_STORED = 0x02  # packet type: "I saved your command"
TYPE_NACK = 0x03       # packet type: "I refuse this"
TYPE_DONE = 0x04       # packet type: final result
TYPE_TM = 0x05         # packet type: health report (housekeeping)
TYPE_TEST_DATA = 0x07  # packet type: test text

CMD_PING = 0x01                # command codes, used inside a telecommand
CMD_GET_STATUS = 0x02
CMD_SET_OUTPUT = 0x03
CMD_GET_OUTPUT = 0x04
CMD_GET_FAULT_COUNTERS = 0x05

# Dictionaries: look up a number, get its meaning (ICD section 3.4 and 3.5)
COMMAND_NAMES = {
    0x00: "TEST_DATA",
    0x01: "PING",
    0x02: "GET_STATUS",
    0x03: "SET_OUTPUT",
    0x04: "GET_OUTPUT",
    0x05: "GET_FAULT_COUNTERS",
}
RESULT_NAMES = {
    0x00: "success",
    0x01: "unsupported command",
    0x02: "execution failed",
    0x03: "confirmed transfer or storage failure",
    0x04: "uncertain outcome, do not repeat blindly",
}
STATE_NAMES = {0x00: "OFF", 0x01: "ON"}
HEALTH_NAMES = {0x00: "healthy", 0x01: "degraded", 0x02: "error"}
NODE_NAMES = {0x01: "STM32", 0x02: "Nano"}
# Status flags: bit 0 is the first name, bit 1 the second, and so on.
FLAG_NAMES = ["ready", "receiving a message", "IMU available", "CAN error", "previous reset"]
ERROR_NAMES = {
    0x00: "no error",
    0x01: "CRC error",
    0x02: "Hamming error that cannot be corrected",
    0x03: "sequence error",
    0x04: "invalid length or framing",
    0x05: "unsupported version",
    0x06: "invalid command",
    0x07: "receiver busy",
    0x08: "execution error",
    0x09: "message timeout",
    0x0A: "invalid character",
    0x0B: "link timeout",
    0x0C: "sensor error",
    0x0D: "storage error",
    0x0E: "reset detected",
    0x0F: "invalid flags",
    0x10: "CAN bus-off",
    0x11: "heartbeat missing",
    0x12: "storage full",
    0x13: "ID conflict",
    0x14: "uncertain recovery",
    0x15: "invalid parameter",
    0x16: "unknown or stale message ID",
}

# Where the 8 data bits sit in a Hamming codeword (ICD section 3.5)
DATA_POSITIONS = [3, 5, 6, 7, 9, 10, 11, 12]

OUTPUT_ID = 0x00  # the only output in the demo
MAX_LENGTH = 100  # most original payload bytes allowed in one packet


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


def read_packet(link):
    """Read one packet and split it into fields. Return None if that fails."""
    # Wait for the start byte. Anything before it is skipped.
    start = link.read(1)
    while start != SOF:
        if start == b"":
            print("No packet: nothing arrived in time.")
            return None
        show(f"Skipped {hex_text(start)}, because it is not a start byte")
        start = link.read(1)
    show(f"Start byte found:  {hex_text(start)}")

    # The next 4 bytes are always TYPE, MSG_ID and LENGTH.
    header = link.read(4)
    if len(header) < 4:
        print("Rejected: the packet stopped inside the header.")
        return None
    length = int.from_bytes(header[2:4], "big")
    show(f"Header:            {hex_text(header)}, so the length is {length}")
    if length > MAX_LENGTH:
        print("Rejected: the length is above 100.")
        return None

    # The length tells us how many bytes are still to come.
    remaining = 2 * length + 3
    rest = link.read(remaining)
    show(f"Still to read:     2 x {length} + 3 = {remaining} bytes, got {len(rest)}")
    if len(rest) < remaining:
        print("Rejected: the packet stopped too early.")
        return None

    # Cut the rest into payload, CRC (2 bytes) and end byte (1 byte).
    encoded = rest[:-3]
    crc = rest[-3:-1]
    end = rest[-1:]
    show(f"Encoded payload:   {hex_text(encoded)}")
    show(f"CRC:               {hex_text(crc)}")
    show(f"End byte:          {hex_text(end)}")
    if end != EOF:
        print("Rejected: the last byte is not the end byte 03.")
        return None

    return header, encoded, crc


def check_packet(header, encoded, crc):
    """Repair the payload and check the CRC. Return the payload, or None."""
    # Decode 2 bytes at a time.
    payload = b""
    for i in range(0, len(encoded), 2):
        byte = hamming_decode(encoded[i:i + 2])
        if byte is None:
            print("Rejected: Hamming cannot repair the payload.")
            return None
        payload = payload + bytes([byte])

    # Calculate the CRC ourselves and compare it with the one we received.
    our_crc = crc16(header + payload).to_bytes(2, "big")
    show(f"CRC received: {hex_text(crc)}, CRC calculated: {hex_text(our_crc)}")
    if our_crc != crc:
        print("Rejected: the CRC does not match.")
        return None

    return payload


def read_number(data, start, size):
    """Read one number of some bytes, high byte first."""
    return int.from_bytes(data[start:start + size], "big")


def explain_status(data):
    """Explain the 6 data bytes of GET_STATUS (ICD section 3.4)."""
    health = HEALTH_NAMES.get(data[0], "unknown")
    flags = []
    for bit in range(5):
        if (data[1] >> bit) & 1:
            flags.append(FLAG_NAMES[bit])
    uptime = read_number(data, 2, 2)
    waiting = read_number(data, 4, 2)
    return f"{health}, flags: {flags}, running for {uptime} s, {waiting} records waiting"


def explain_counters(data):
    """Explain five counters of 4 bytes each (ICD section 3.4)."""
    return (
        f"resets {read_number(data, 0, 4)}, "
        f"resends {read_number(data, 4, 4)}, "
        f"faulty messages {read_number(data, 8, 4)}, "
        f"repaired codewords {read_number(data, 12, 4)}, "
        f"storage errors {read_number(data, 16, 4)}"
    )


def explain_housekeeping(payload):
    """Explain the 27 bytes of a health report (ICD section 3.4)."""
    node = NODE_NAMES.get(payload[0], "unknown node")
    health = HEALTH_NAMES.get(payload[1], "unknown")
    last_error = ERROR_NAMES.get(payload[2], "unknown")
    return (
        f"HEALTH REPORT from {node}: {health}, last error: {last_error}, "
        + explain_counters(payload[3:23])
        + f", records waiting {read_number(payload, 23, 2)}"
        + f", CAN error counters: transmit {payload[25]}, receive {payload[26]}"
    )


def explain_done(payload):
    """Turn the payload of a DONE packet into a readable sentence."""
    result = payload[0]
    command = payload[1]
    data = payload[2:]
    show(f"Result code {result:02X}, command {command:02X}, data: {hex_text(data)}")

    text = "DONE: " + COMMAND_NAMES.get(command, "unknown command")
    text = text + ", " + RESULT_NAMES.get(result, "unknown result")

    # After a failure, the data is one error code.
    if result != 0x00 and len(data) == 1:
        return text + f", error {data[0]:02X} ({ERROR_NAMES.get(data[0], 'unknown')})"

    # After SET_OUTPUT or GET_OUTPUT, the data is the output ID and its state.
    if command in [CMD_SET_OUTPUT, CMD_GET_OUTPUT] and len(data) == 2:
        return text + f", output {data[0]} is {STATE_NAMES.get(data[1], 'unknown')}"

    # The other commands each have their own result data.
    if command == CMD_GET_STATUS and len(data) == 6:
        return text + ", " + explain_status(data)
    if command == CMD_GET_FAULT_COUNTERS and len(data) == 20:
        return text + ", " + explain_counters(data)
    if command == 0x00 and len(data) == 4:
        return text + f", {read_number(data, 0, 2)} characters, CRC of the text {hex_text(data[2:4])}"

    # Anything unexpected: show the bytes instead of guessing.
    if len(data) > 0:
        return text + f", data {hex_text(data)}"
    return text


def explain_reply(packet_type, payload):
    """Turn a checked packet into a readable sentence (ICD section 3.2)."""
    if packet_type == TYPE_ACK_STORED and payload == b"\x00":
        return "ACK_STORED: the STM32 saved the command"
    if packet_type == TYPE_ACK_STORED and payload == b"\x01":
        return "ACK_STORED: the STM32 already had this identical command"
    if packet_type == TYPE_NACK and len(payload) == 1:
        error = payload[0]
        return f"NACK: refused, error {error:02X} ({ERROR_NAMES.get(error, 'unknown')})"
    if packet_type == TYPE_DONE and len(payload) >= 2:
        return explain_done(payload)
    if packet_type == TYPE_TM and len(payload) == 27:
        return explain_housekeeping(payload)
    if packet_type in [TYPE_TC, TYPE_TEST_DATA]:
        return "This is our own message coming back, not a reply"
    return f"Type {packet_type:02X} with payload {hex_text(payload)} is not a known reply"


def explain_command(packet_type, payload):
    """Describe in words what we are sending."""
    if packet_type == TYPE_TEST_DATA:
        return "TEST_DATA: " + payload.decode("ascii")
    text = COMMAND_NAMES[payload[0]]
    if payload[0] == CMD_SET_OUTPUT:
        text = text + f": output {payload[1]} to {STATE_NAMES[payload[2]]}"
    return text


def log(direction, msg_id, packet, payload, meaning):
    """Add one line to the log file."""
    time = datetime.now().isoformat(sep=" ", timespec="milliseconds")
    is_new_file = not os.path.exists(LOG_FILE)

    with open(LOG_FILE, "a") as file:
        if is_new_file:
            file.write("time;direction;message ID;packet bytes;decoded payload;meaning\n")
        fields = [time, direction, str(msg_id), hex_text(packet), hex_text(payload), meaning]
        file.write(";".join(fields) + "\n")

    show(f"Saved in {LOG_FILE}: {direction} at {time}")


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
        if len(text) > MAX_LENGTH or not text.isascii() or not text.isalnum():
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
show(f"Packet length:    8 + 2 x {len(payload)} = {len(packet)} bytes")

print()
print("--- 3. Send ---")
link = serial.serial_for_url(
    PORT,
    baudrate=115200,
    bytesize=serial.EIGHTBITS,
    parity=serial.PARITY_EVEN,
    stopbits=serial.STOPBITS_ONE,
    timeout=2,  # seconds, from the ICD
)

# Log first: if the log file cannot be written, nothing is sent.
log("SENT", MSG_ID, packet, payload, explain_command(packet_type, payload))

#link.write(packet)
#---forcing response---
#link.write(bytes.fromhex("02 02 01 00 01 00 00 10 0A 03")) #forcing response: ACK_STORED: The STM32 saved the command
#link.write(bytes.fromhex("02 03 01 00 01 10 07 AA 7A 03")) #forcing response: NACK: refused, error 01 (CRC error)
#link.write(bytes.fromhex("02 04 01 00 04 00 00 00 1E 00 00 10 07 46 45 03")) #forcing response: DONE: SET_OUTPUT, success, output 0 is ON
#link.write(bytes.fromhex("02 04 01 00 03 10 19 00 1E 00 4B 54 4F 03")) #forcing response: DONE: SET_OUTPUT, execution failed, error 08 (execution error)
#---playing STM---
#link.write(build_packet(TYPE_DONE, 1, bytes.fromhex("00 02 00 01 00 78 00 00")))
#link.write(build_packet(TYPE_DONE, 1, bytes.fromhex("00 05 00 00 00 01 00 00 00 03 00 00 00 02 00 00 00 05 00 00 00 00")))
#link.write(build_packet(TYPE_TM, 255, bytes.fromhex("02 00 00 00 00 00 01" + " 00" * 20)))
link.write(packet.replace(b"\x10\x07", b"\x10\x27")) #single flipped bit

print("Sent:", hex_text(packet))

print()
print("--- 4. Read ---")
received = read_packet(link)
link.close()

if received is None:
    log("ERROR", MSG_ID, b"", b"", "no valid packet was received")
    sys.exit("No valid packet was received.")

header, encoded, crc = received

print()
print("--- 5. Repair and check ---")
received_payload = check_packet(header, encoded, crc)

if received_payload is None:
    log("ERROR", MSG_ID, b"", b"", "no valid packet was received")
    sys.exit("No valid packet was received.")

print("Received payload:", hex_text(received_payload))

print()
print("--- 6. Meaning ---")
reply_type = header[0]
reply_id = header[1]
meaning = explain_reply(reply_type, received_payload)
print(f"Message ID {reply_id}:", meaning)

received_packet = SOF + header + encoded + crc + EOF
log("RECEIVED", reply_id, received_packet, received_payload, meaning)
