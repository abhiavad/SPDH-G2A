"""Fixed values from the ICD. Only change these if the ICD changes."""

# Start and end of every packet (section 3.2)
SOF = b"\x02"
EOF = b"\x03"
MAX_LENGTH = 100  # most original payload bytes allowed in one packet
LAST_MSG_ID = 0xFE  # last ID for a command. FF is only for health reports and STATUS_REQ

# Packet types (section 3.2)
TYPE_TC = 0x01          # telecommand
TYPE_ACK_STORED = 0x02  # "I saved your command"
TYPE_NACK = 0x03        # "I refuse this"
TYPE_DONE = 0x04        # final result
TYPE_TM = 0x05          # health report (housekeeping)
TYPE_TEST_DATA = 0x07   # test text

# How long to wait for a reply, in seconds (section 3.1)
ACK_TIMEOUT = 2
DONE_TIMEOUT = 5

# Command codes, used inside a telecommand (section 3.4)
CMD_TEST_DATA = 0x00  # only used in the DONE of a TEST_DATA message
CMD_PING = 0x01
CMD_GET_STATUS = 0x02
CMD_SET_OUTPUT = 0x03
CMD_GET_OUTPUT = 0x04
CMD_GET_FAULT_COUNTERS = 0x05

OUTPUT_ID = 0x00  # the only output in the demo

# How many payload bytes each command has in total (section 3.4)
COMMAND_LENGTHS = {
    CMD_PING: 1,
    CMD_GET_STATUS: 1,
    CMD_SET_OUTPUT: 3,
    CMD_GET_OUTPUT: 2,
    CMD_GET_FAULT_COUNTERS: 1,
}

# Error codes, used inside a NACK (section 3.5). ERROR_NAMES below has all of them.
ERR_CRC = 0x01
ERR_HAMMING = 0x02
ERR_LENGTH = 0x04
ERR_COMMAND = 0x06
ERR_BUSY = 0x07
ERR_CHARACTER = 0x0A
ERR_ID_CONFLICT = 0x13
ERR_PARAMETER = 0x15
ERR_OLD_ID = 0x16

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
