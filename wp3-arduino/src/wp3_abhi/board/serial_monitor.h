/*
 * serial_monitor.h: tells on the Serial Monitor which received frames were not right.
 *
 * Responsibilities
 *   - show what arrived, which byte and bit were wrong, what it must be, and what the program did
 *   - show the totals when all reports are printed
 *   - never make the program wait: print a line only when it fits in the empty buffer of Serial, and
 *     leave reports out, with a count, when too many come at once
 * Not here
 *   - repairing, refusing and counting: tc_receiver and diagnostics. This module only looks
 *   - telling the STM32: the NACK, the housekeeping and TM_STATUS already do that
 *
 * [OWN] The whole file. No document asks for this text, and it is not part of any interface.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <stdint.h>
#include "../program/diagnostics.h"
#include "../program/interfaces.h"
#include "../program/wp3_config.h"

class SerialMonitor : public ProblemLog {
public:
    SerialMonitor() : count_(0), leftOut_(0), line_(RECEIVED) {}

    void add(const ProblemReport& report) override;
    void printLine(const Diagnostics& totals);  // once per loop: at most one line
    bool quiet() const { return count_ == 0 && line_ == RECEIVED; }  // everything is printed

private:
    // The lines of one report, then the two lines with the totals.
    enum Line : uint8_t { RECEIVED, CODEWORD_1, CODEWORD_2, CODEWORD_3, REASON, ANSWER, TOTALS, TOTALS_2 };

    void printReport(const ProblemReport& report);
    void nextLine();

    ProblemReport reports_[cfg::MONITOR_REPORTS];
    uint8_t count_;
    uint8_t leftOut_;  // stops at 255
    uint8_t line_;     // the next line to print
};
