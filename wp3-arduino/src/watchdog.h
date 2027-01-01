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
#include <avr/io.h>
#include <avr/wdt.h>
#include "wp3_config.h"

// After a watchdog restart the watchdog stays on, with about 15 ms:
// [AVRLIBC avr/wdt.h "It is therefore required to turn off the watchdog early during program
// startup"]. The Uno's bootloader already does this
// [CORE optiboot.c "void appStart() { watchdogConfig(WATCHDOG_OFF);"], but another way of
// programming, or another bootloader, may not. The function runs before setup().
#ifdef __AVR__
void watchdogOffAtStart() __attribute__((naked, used, section(".init3")));
void watchdogOffAtStart() {
    MCUSR = 0;  // [AVRLIBC avr/wdt.h "clearing the watchdog reset flag before disabling the watchdog is required"]
    wdt_disable();
}
#endif

inline void startWatchdog() { wdt_enable(cfg::WATCHDOG_TIME); }
inline void feedWatchdog() { wdt_reset(); }
