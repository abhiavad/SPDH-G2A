/*
 * usb_text.h: the lines that the USB tests and the CAN check print on the Serial Monitor.
 *
 * Responsibilities
 *   - one line per test result, one line with the total
 * Not here
 *   - bytes and frames: board/serial_text, which the real program uses too
 *
 * [OWN] The whole file is a test aid.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <Arduino.h>

void printResult(const __FlashStringHelper* name, bool ok);
void printTotal(uint8_t passed, uint8_t of);
void printNumber(const __FlashStringHelper* name, long number);
