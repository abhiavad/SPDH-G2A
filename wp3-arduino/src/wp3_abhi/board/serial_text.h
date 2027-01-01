/*
 * serial_text.h: how a byte and a frame look on the Serial Monitor.
 *
 * Responsibilities
 *   - a byte as two hexadecimal digits, a frame as its CAN ID and its bytes
 * Not here
 *   - when something is printed: serial_monitor, usb_tests and can_check
 *
 * [OWN] The whole file. No document asks for these texts.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <Arduino.h>
#include "../program/can_frame.h"

void printByte(uint8_t value);
void printFrame(char before, const CanFrame& frame);  // one line. In the tests '>' is to this board, '<' from it
