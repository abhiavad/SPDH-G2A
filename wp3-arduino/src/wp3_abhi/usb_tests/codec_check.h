/*
 * codec_check.h: checks Jos's Hamming and CRC-16 code, and our frames, on the processor it runs on.
 *
 * Responsibilities
 *   - compare with the reference values in ICD v1.0, sections 3.5 and 3.6
 *   - try every byte with every one-bit and two-bit error
 * Not here
 *   - the comparison with Simon's code: tests/wp3_abhi/test_codec.cpp, on a computer
 *
 * [OWN] The whole file is a test aid.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once

void checkCodec();  // prints one line per test
