/*
 * usb_text.h: the lines that the USB tests and the CAN check print on the Serial Monitor.
 *
 * Responsibilities
 *   - one line per test result, one line per frame, one line with the total
 *
 * [OWN] The whole file is a test aid.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <Arduino.h>
#include "../program/can_frame.h"

void printResult(const __FlashStringHelper* name, bool ok);
void printTotal(uint8_t passed, uint8_t of);
void printNumber(const __FlashStringHelper* name, long number);
void printFrame(char direction, const CanFrame& frame);  // '>' to this board, '<' from it
