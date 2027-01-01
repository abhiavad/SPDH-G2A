// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// TEST STAND-IN for avr/wdt.h: remembers the setting and counts the calls.
#pragma once
#define WDTO_4S 8
extern int watchdogTime, watchdogFeeds;
inline void wdt_enable(int time) { watchdogTime = time; }
inline void wdt_reset() { watchdogFeeds++; }
