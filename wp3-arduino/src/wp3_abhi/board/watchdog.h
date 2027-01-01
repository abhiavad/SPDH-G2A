/*
 * watchdog.h: restarts this board when the main loop hangs.
 *
 * Responsibilities
 *   - own the watchdog time [P-28], and start the watchdog with it
 *   - switch it off early after a restart, as avr-libc prescribes
 * Not here
 *   - what happens after the restart: WP4 decides that, wp4_store.cpp carries it out
 *
 * Source: [WP4 "Measure how long one save takes (expected: up to 0.5 s), and set the watchdog longer than that"] and
 *         [AVRLIBC avr/wdt.h "Reset the watchdog timer. When the watchdog timer is enabled, a call
 *         to this instruction is required before the timer expires"]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include <avr/wdt.h>

// [P-28] The board restarts when one loop takes longer than 4 seconds.
// Why: one loop does at most one storage step. The longest step is saving a result, which
// WP4 tries three times [WP4-CODE config.h "const uint8_t SAVE_RESULT_ATTEMPTS = 3;"].
// One try writes 136 bytes and the marker once more: 137 writes of 3.3 ms
// [AVR p.25 "EEPROM write (from CPU) | 26,368 | 3.3ms"] = 0.45 s, so three tries take 1.4 s.
// Measured by Abhi on the real Uno, 1 January 2027: 473 ms for the slowest save, so 1.42 s for
// three, and 395 ms for the longest loop of the USB tests.
// 4 s leaves a margin of more than two times. [AVRLIBC avr/wdt.h "#define WDTO_4S     8"]
// Measure again when Lucho's save function changes. WDTO_8S is the longest time there is.
const uint8_t WATCHDOG_TIME = WDTO_4S;

inline void startWatchdog() { wdt_enable(WATCHDOG_TIME); }
inline void feedWatchdog() { wdt_reset(); }
