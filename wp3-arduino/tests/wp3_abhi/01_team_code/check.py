# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
"""
check.py of step 1: Simon's CRC-16 and Hamming code against the reference values of the ICD.

Responsibilities
  - check his code, because test.cpp uses his answers to check Jos's code
  - write his answers for every byte, every codeword and 1000 messages to build/simon_codec.h
Not here
  - Jos's code: test.cpp
"""
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import simon
import error_protection as his
import icd
import settings

settings.SHOW_STEPS = False

# ==========================================================
# REFERENCE VALUES
# ==========================================================

CHECKS = [
    # [ICD 3.5 "29B1"] and [ICD 3.6 "DEA2"]
    ("CRC-16 of 123456789", his.crc16(b"123456789"), 0x29B1),
    ("CRC-16 of SET_OUTPUT", his.crc16(bytes([1, 1, 0, 3, 3, 0, 1])), 0xDEA2),
    # The codeword of 'A' (41) is 14 84. One wrong bit is repaired, two are not.
    ("codeword of 41", his.hamming_encode(0x41), b"\x14\x84"),
    ("14 85 repaired", his.hamming_decode(b"\x14\x85"), 0x41),
    ("14 87 refused", his.hamming_decode(b"\x14\x87"), None),
]

# ==========================================================
# HIS ANSWERS, AS TABLES FOR test.cpp
# ==========================================================


def numbers(data):
    return ",".join(str(n) for n in data)


def write_answers(path):
    random.seed(1)  # the same messages in every run
    encoded = [int.from_bytes(his.hamming_encode(b), "big") for b in range(256)]
    decoded = [his.hamming_decode(w.to_bytes(2, "big")) for w in range(65536)]
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Made by 01_team_code/check.py from Simon's code. Do not edit.\n#pragma once\n#include <stdint.h>\n")
        f.write("static const uint16_t SIMON_ENCODE[256] = {%s};\n" % numbers(encoded))
        f.write("static const int16_t SIMON_DECODE[65536] = {%s};\n" % numbers(-1 if b is None else b for b in decoded))
        f.write("struct SimonMessage { uint8_t bytes[104]; uint16_t crc; };\n"
                "static const SimonMessage SIMON_MESSAGES[] = {\n")
        for _ in range(1000):
            length = random.randint(1, icd.MAX_LENGTH)
            message = bytes([random.randrange(256), random.randrange(256), 0, length]) \
                + bytes(random.randrange(256) for _ in range(length))
            f.write("{{%s},%d},\n" % (numbers(message), his.crc16(message)))
        f.write("};\n")


problems = [name for name, got, expected in CHECKS if got != expected]
for name in problems:
    print("FAIL " + name)
print("Simon's codec against the ICD: %d checks, %d failed" % (len(CHECKS), len(problems)))
write_answers(os.path.join(simon.BUILD, "simon_codec.h"))
sys.exit(1 if problems else 0)
