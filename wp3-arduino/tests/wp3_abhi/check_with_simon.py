#!/usr/bin/env python3
# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
"""
check_with_simon.py: compares WP3 with Simon's ground station code. Needs only Python.

Usage, in the folder wp3-arduino:
    python tests/wp3_abhi/check_with_simon.py                 compare the fixed values
    python tests/wp3_abhi/check_with_simon.py --reference X   also write Simon's answers to the file
                                                              X, for test_codec.cpp and test_command_executor.cpp
    python tests/wp3_abhi/check_with_simon.py --code X        use his code in folder X, not in gs/

Responsibilities
  - the same number in icd.h (or in Lucho's config.h, which icd.h uses) and in Simon's icd.py, for
    every value that both have
  - Simon's CRC-16 and Hamming give the reference values of the ICD
  - write what his code gives for every byte, every codeword, and a list of messages and commands
Not here
  - his code: it is read from his own folder gs/, and nothing is written there
"""
import os
import random
import re
import socket
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
WP3 = os.path.dirname(os.path.dirname(HERE))


def option(name, otherwise=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else otherwise


SIMON = os.path.abspath(option("--code", os.path.join(os.path.dirname(WP3), "gs")))
if not os.path.exists(os.path.join(SIMON, "error_protection.py")):
    sys.exit("error: Simon's code is not in " + SIMON + ". The tests need the whole repository, not only wp3-arduino")
sys.path.insert(0, SIMON)

# ==========================================================
# SIMON'S CODE
# ==========================================================

def load_fake_stm32():
    """His simulated boards, without starting them. The file starts its server when it is imported,
    so the server is replaced by the Ctrl+C that his file already handles."""
    def no_server(*_args, **_options):
        raise KeyboardInterrupt
    real, screen = socket.create_server, sys.stdout
    socket.create_server = no_server
    with open(os.devnull, "w") as nowhere:
        sys.stdout = nowhere
        try:
            import fake_STM32
        finally:
            socket.create_server, sys.stdout = real, screen
    return fake_STM32


import error_protection as simon
import icd as simon_icd
import settings

settings.SHOW_STEPS = False
boards = load_fake_stm32()

# ==========================================================
# FIXED VALUES
# ==========================================================

# our name in icd.h -> his value
SAME = {
    "MAX_PAYLOAD": simon_icd.MAX_LENGTH,
    "MSG_ID_NONE": simon_icd.LAST_MSG_ID + 1,
    "MESSAGE_ACK_MS": simon_icd.ACK_TIMEOUT * 1000,
    "TYPE_TC": simon_icd.TYPE_TC,
    "TYPE_DONE": simon_icd.TYPE_DONE,
    "TYPE_TM": simon_icd.TYPE_TM,
    "TYPE_TEST_DATA": simon_icd.TYPE_TEST_DATA,
    "CMD_TEST_DATA": simon_icd.CMD_TEST_DATA,
    "CMD_PING": simon_icd.CMD_PING,
    "CMD_GET_STATUS": simon_icd.CMD_GET_STATUS,
    "CMD_SET_OUTPUT": simon_icd.CMD_SET_OUTPUT,
    "CMD_GET_OUTPUT": simon_icd.CMD_GET_OUTPUT,
    "CMD_GET_FAULT_COUNTERS": simon_icd.CMD_GET_FAULT_COUNTERS,
    "OUTPUT_ID": simon_icd.OUTPUT_ID,
    "ERR_CRC": simon_icd.ERR_CRC,
    "ERR_HAMMING": simon_icd.ERR_HAMMING,
    "ERR_LENGTH": simon_icd.ERR_LENGTH,
    "ERR_COMMAND": simon_icd.ERR_COMMAND,
    "ERR_BUSY": simon_icd.ERR_BUSY,
    "ERR_CHARACTER": simon_icd.ERR_CHARACTER,
    "ERR_ID_CONFLICT": simon_icd.ERR_ID_CONFLICT,
    "ERR_PARAMETER": simon_icd.ERR_PARAMETER,
    "ERR_UNKNOWN_ID": simon_icd.ERR_OLD_ID,
}
# our name -> the word that his list of names has for that number
NAMES = [
    (simon_icd.STATE_NAMES, {"OUTPUT_OFF": "OFF", "OUTPUT_ON": "ON"}),
    (simon_icd.NODE_NAMES, {"NODE_NANO": "Nano"}),
    (simon_icd.HEALTH_NAMES, {"HEALTH_HEALTHY": "healthy", "HEALTH_DEGRADED": "degraded", "HEALTH_ERROR": "error"}),
    (simon_icd.RESULT_NAMES, {"RESULT_SUCCESS": "success", "RESULT_UNSUPPORTED": "unsupported command",
                              "RESULT_EXEC_FAILED": "execution failed"}),
    (simon_icd.ERROR_NAMES, {"ERR_NONE": "no error", "ERR_SEQUENCE": "sequence error", "ERR_VERSION": "unsupported version",
                             "ERR_EXECUTION": "execution error", "ERR_MESSAGE_TIMEOUT": "message timeout",
                             "ERR_LINK_TIMEOUT": "link timeout", "ERR_STORAGE": "storage error",
                             "ERR_FLAGS": "invalid flags", "ERR_HEARTBEAT": "heartbeat missing",
                             "ERR_STORAGE_FULL": "storage full"}),
]


def constants(*place):
    with open(os.path.join(WP3, "src", *place), encoding="utf-8") as f:
        return f.read()


def our_values():
    """Every constant of icd.h. It takes some from Lucho's config.h, by "using" or by name."""
    number = re.compile(r"^const uint\d+_t\s+(\w+)\s*=\s*(\w+);", re.M)
    lucho = {name: int(value, 0) for name, value in number.findall(constants("wp4_lucho", "config.h"))}
    icd = constants("wp3_abhi", "program", "icd.h")
    ours = {name: lucho.get(name) for name in re.findall(r"^using ::(\w+);", icd, re.M)}
    for name, value in number.findall(icd):
        ours[name] = int(value, 0) if value[0].isdigit() else lucho.get(value)
    return ours


def compare_values():
    ours, problems, count = our_values(), [], 0
    for name, his in SAME.items():
        count += 1
        if ours.get(name) != his:
            problems.append("%s: ours %s, Simon's %s" % (name, ours.get(name), his))
    for names, expected in NAMES:
        for name, word in expected.items():
            count += 1
            if names.get(ours.get(name)) != word:
                problems.append("%s = %s: Simon calls that number '%s'" % (name, ours.get(name), names.get(ours.get(name))))
    return count, problems


# [ICD 3.5 "29B1"], [ICD 3.6 "DEA2"] and the codewords of [ICD 3.6]
def check_reference_values():
    problems = []
    if simon.crc16(b"123456789") != 0x29B1 or simon.crc16(bytes([1, 1, 0, 3, 3, 0, 1])) != 0xDEA2:
        problems.append("Simon's crc16 does not give the reference values of the ICD")
    if simon.hamming_encode(0x41) != b"\x14\x84" or simon.hamming_decode(b"\x14\x85") != 0x41 \
            or simon.hamming_decode(b"\x14\x87") is not None:
        problems.append("Simon's Hamming code does not give the reference values of the ICD")
    return problems


# ==========================================================
# HIS ANSWERS, AS A TABLE FOR THE C++ TESTS
# ==========================================================

def numbers(data):
    return ",".join(str(n) for n in data)


def command_list():
    """Messages for the command check. The order matters for SET_OUTPUT and GET_OUTPUT."""
    tc, text = simon_icd.TYPE_TC, simon_icd.TYPE_TEST_DATA
    for code in range(256):
        for length in (1, 2, 3, 4):
            yield tc, bytes([code]) + bytes(length - 1)
    for output in (0, 1, 255):
        for state in (1, 0, 2, 255, 1):
            yield tc, bytes([simon_icd.CMD_SET_OUTPUT, output, state])
            yield tc, bytes([simon_icd.CMD_GET_OUTPUT, output])
    for character in range(256):
        yield text, bytes([character])
    for length in range(1, simon_icd.MAX_LENGTH + 1, 11):
        yield text, bytes(ord("0") + i % 10 for i in range(length))


def write_reference(path):
    random.seed(1)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Made by check_with_simon.py from Simon's code. Do not edit.\n"
                "#pragma once\n#include <stdint.h>\n")
        f.write("static const uint16_t SIMON_ENCODE[256] = {%s};\n"
                % numbers(int.from_bytes(simon.hamming_encode(b), "big") for b in range(256)))
        decoded = (simon.hamming_decode(w.to_bytes(2, "big")) for w in range(65536))
        f.write("static const int16_t SIMON_DECODE[65536] = {%s};\n" % numbers(-1 if b is None else b for b in decoded))
        f.write("struct SimonMessage { uint8_t bytes[104]; uint16_t crc; };\nstatic const SimonMessage SIMON_MESSAGES[] = {\n")
        for _ in range(1000):
            length = random.randint(1, simon_icd.MAX_LENGTH)
            message = bytes([random.randrange(256), random.randrange(256), 0, length]) \
                + bytes(random.randrange(256) for _ in range(length))
            f.write("{{%s},%d},\n" % (numbers(message), simon.crc16(message)))
        f.write("};\nstruct SimonCommand { uint8_t type, length, payload[100], error, resultLength, result[22]; };\n"
                "static const SimonCommand SIMON_COMMANDS[] = {\n")
        for packet_type, payload in command_list():
            error = boards.check_command(packet_type, payload)
            result = boards.carry_out(packet_type, payload) if error is None else b""
            f.write("{%d,%d,{%s},%d,%d,{%s}},\n" % (packet_type, len(payload), numbers(payload), error or 0,
                                                   len(result), numbers(result) or "0"))
        f.write("};\n")


def main():
    count, problems = compare_values()
    problems += check_reference_values()
    for line in problems:
        print("FAIL " + line)
    print("Fixed values against Simon's: %d checks, %d problems" % (count, len(problems)))
    if option("--reference"):
        write_reference(option("--reference"))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
