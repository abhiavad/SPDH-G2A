/*
 * can_check.h: checks the CAN module, without the rest of the program [P-29].
 *
 * Responsibilities
 *   - step 1: a loopback inside the MCP2515. Checks the SPI wiring and the CS pin. No bus needed
 *   - step 2: print every frame from the bus. Checks speed, crystal value and transceiver
 * Not here
 *   - starting the chip: CanAdafruit, with the same settings as the real program
 *
 * Source: [WP3 "Configure MCP2515 via SPI and verify CAN module clock/baud settings, transceiver
 *         and pins."]
 *
 * [OWN] The whole file is a test aid.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include "../board/can_adafruit.h"

bool checkLoopback(Adafruit_MCP2515& chip, CanPort& can);  // after can.begin()
void printBusFrames(CanPort& can);                         // once per loop
