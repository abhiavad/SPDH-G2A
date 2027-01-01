"""Meanings: turn the numbers in a message into words."""
import icd
from logbook import hex_text, show


def read_number(data, start, size):
    """Read one number of some bytes, high byte first."""
    return int.from_bytes(data[start:start + size], "big")


def explain_status(data):
    """Explain the 6 data bytes of GET_STATUS (ICD section 3.4)."""
    health = icd.HEALTH_NAMES.get(data[0], "unknown")
    flags = []
    for bit in range(5):
        if (data[1] >> bit) & 1:
            flags.append(icd.FLAG_NAMES[bit])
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
    node = icd.NODE_NAMES.get(payload[0], "unknown node")
    health = icd.HEALTH_NAMES.get(payload[1], "unknown")
    last_error = icd.ERROR_NAMES.get(payload[2], "unknown")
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

    text = "DONE: " + icd.COMMAND_NAMES.get(command, "unknown command")
    text = text + ", " + icd.RESULT_NAMES.get(result, "unknown result")

    # After a failure, the data is one error code.
    if result != 0x00 and len(data) == 1:
        return text + f", error {data[0]:02X} ({icd.ERROR_NAMES.get(data[0], 'unknown')})"

    # After SET_OUTPUT or GET_OUTPUT, the data is the output ID and its state.
    if command in [icd.CMD_SET_OUTPUT, icd.CMD_GET_OUTPUT] and len(data) == 2:
        return text + f", output {data[0]} is {icd.STATE_NAMES.get(data[1], 'unknown')}"

    # The other commands each have their own result data.
    if command == icd.CMD_GET_STATUS and len(data) == 6:
        return text + ", " + explain_status(data)
    if command == icd.CMD_GET_FAULT_COUNTERS and len(data) == 20:
        return text + ", " + explain_counters(data)
    if command == 0x00 and len(data) == 4:
        return text + f", {read_number(data, 0, 2)} characters, CRC of the text {hex_text(data[2:4])}"

    # Anything unexpected: show the bytes instead of guessing.
    if len(data) > 0:
        return text + f", data {hex_text(data)}"
    return text


def explain_reply(packet_type, payload):
    """Turn a checked packet into a readable sentence (ICD section 3.2)."""
    if packet_type == icd.TYPE_ACK_STORED and payload == b"\x00":
        return "ACK_STORED: the STM32 saved the command"
    if packet_type == icd.TYPE_ACK_STORED and payload == b"\x01":
        return "ACK_STORED: the STM32 already had this identical command"
    if packet_type == icd.TYPE_NACK and len(payload) == 1:
        error = payload[0]
        return f"NACK: refused, error {error:02X} ({icd.ERROR_NAMES.get(error, 'unknown')})"
    if packet_type == icd.TYPE_DONE and len(payload) >= 2:
        return explain_done(payload)
    if packet_type == icd.TYPE_TM and len(payload) == 27:
        return explain_housekeeping(payload)
    if packet_type in [icd.TYPE_TC, icd.TYPE_TEST_DATA]:
        return "This is our own message coming back, not a reply"
    return f"Type {packet_type:02X} with payload {hex_text(payload)} is not a known reply"


def explain_command(packet_type, payload):
    """Describe in words what we are sending."""
    if packet_type == icd.TYPE_TEST_DATA:
        return "TEST_DATA: " + payload.decode("ascii")
    text = icd.COMMAND_NAMES[payload[0]]
    if payload[0] == icd.CMD_SET_OUTPUT:
        text = text + f": output {payload[1]} to {icd.STATE_NAMES[payload[2]]}"
    return text
