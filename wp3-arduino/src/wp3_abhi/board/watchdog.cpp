// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "watchdog.h"
#include <avr/io.h>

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
