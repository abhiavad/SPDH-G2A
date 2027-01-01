/*
 * watchdog.h: restarts this board when the main loop hangs.
 *
 * Responsibilities
 *   - start the watchdog with the time of wp3_config.h [P-28]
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
#include <avr/wdt.h>
#include "../program/wp3_config.h"

inline void startWatchdog() { wdt_enable(cfg::WATCHDOG_TIME); }
inline void feedWatchdog() { wdt_reset(); }
