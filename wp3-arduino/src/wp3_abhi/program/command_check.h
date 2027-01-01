/*
 * command_check.h: checks the content of a rebuilt message before it may be saved.
 *
 * Input:  type, payload and length, after the CRC was correct
 * Output: icd::ERR_NONE, or the error code for the NACK
 * Source: [WP3 "validate command code and parameters"] and
 *         [ICD 3.5 "check the CRC → check the command and its parameters"]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>

uint8_t checkCommand(uint8_t type, const uint8_t* payload, uint8_t length);
