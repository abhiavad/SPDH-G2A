// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// diagnostics alone.
#include <initializer_list>
#include "../check.h"
#include "../../../src/wp3_abhi/program/diagnostics.h"

static void testCounting() {
    uint32_t n = 0xFFFFFFFEUL;
    Diagnostics::add(n); CHECK(n == 0xFFFFFFFFUL);
    Diagnostics::add(n); CHECK(n == 0xFFFFFFFFUL);  // stops at the maximum
    CHECK(Diagnostics::toByte(0) == 0 && Diagnostics::toByte(255) == 255 && Diagnostics::toByte(256) == 255);
}

static void testErrors() {
    Counters wp4{}; Diagnostics d(wp4);
    CHECK(d.lastError == 0);
    d.error(0x01); CHECK(d.lastError == 0x01 && d.crcErrors == 1 && wp4.faultyMessages == 1);
    // P-07: these codes refuse the content of a frame or message ...
    for (uint8_t code : {0x02, 0x03, 0x04, 0x05, 0x0F, 0x06, 0x0A, 0x15}) d.error(code);
    CHECK(d.lastError == 0x15 && d.crcErrors == 1 && wp4.faultyMessages == 9);
    // ... and these do not.
    for (uint8_t code : {0x07, 0x08, 0x09, 0x0B, 0x0D, 0x11, 0x12, 0x13, 0x16}) d.error(code);
    CHECK(d.lastError == 0x16 && wp4.faultyMessages == 9);
    CHECK(wp4.resets == 0 && wp4.resends == 0 && wp4.fecCorrected == 0 && wp4.storageErrors == 0);
}

static void testEvents() {
    Counters wp4{}; Diagnostics d(wp4);
    d.repaired(0); CHECK(wp4.fecCorrected == 0);
    d.repaired(3); d.segmentAccepted(); d.sentAgain(); d.sentAgain();
    CHECK(wp4.fecCorrected == 3 && d.acceptedSegments == 1 && wp4.resends == 2);
    CHECK(wp4.faultyMessages == 0 && d.lastError == 0);  // events, not errors
}

int main() {
    testCounting(); testErrors(); testEvents();
    return report("Module diagnostics");
}
