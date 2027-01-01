/*
 * storage_check.h: shows, prepares and times the storage memory, when a person asks for it.
 *
 * Responsibilities
 *   - the first empty record [WP4 "Written on purpose by a person, never automatically"]
 *   - the time of one save [WP4 "Measure how long one save takes (expected: up to 0.5 s)"]
 * Not here
 *   - how the memory is read and written: Lucho's Fdir. The order of the steps comes from
 *     [WP4-README "How a board uses it"]
 *
 * These functions use their own Fdir, so the program does not know what they changed. Restart the
 * board after prepareStorage() and timeStorage().
 *
 * [OWN] The whole file is a test aid.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include "../../wp4_lucho/fdir.h"

void showStorage(Memory& memory);     // changes nothing
void prepareStorage(Memory& memory);  // ERASES the saved command and the reset count
bool timeStorage(Memory& memory);     // one message of 100 characters. False = nothing was changed
