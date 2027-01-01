// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// serial_monitor on the simulated Serial port, with only the modules below it.
#include "../check.h"
#include "../frames.h"
#include "../simulated_uno/simulated_uno.h"
#include "../../../src/wp3_abhi/board/serial_monitor.h"

struct Monitor {
    Counters wp4{}; Diagnostics totals{wp4}; SerialMonitor monitor;
    Monitor() { uno = SimulatedUno(); }
    void run(int loops) { for (int i = 0; i < loops; i++) { uno.ms++; monitor.printLine(totals); } }
    std::string tell(ProblemReport r) { uno.serial.clear(); monitor.add(r); run(100); return uno.serial; }
};
static const ProblemReport ONE_BIT = {frameOf(0x101, {2, 0, 0x14, 0x85, 0x13, 0x04, 0x06, 0x18}), ProblemReport::REPAIRED, {}};

static void testTexts() {
    Monitor m;
    m.run(50); CHECK(uno.serial.empty());  // nothing wrong, nothing printed
    m.totals.acceptedSegments = 5; m.wp4.fecCorrected = 1;
    CHECK(m.tell(ONE_BIT) ==
          "Problem in frame: 101 02 00 14 85 13 04 06 18\n"
          "  Byte 3, bit 0 wrong: 85 must be 84. Data byte: 41\n"
          "  Repaired. Nothing has to be sent again\n"
          "Totals: accepted segments 5, repaired 1\n"
          "  refused 0, wrong CRC 0, not shown 0\n");
    CHECK(m.tell({frameOf(0x101, {2, 0, 0x14, 0x87, 0x03, 0x04, 0x06, 0x18}), ProblemReport::REFUSED, {2, 0, 2}}).find(
          "Problem in frame: 101 02 00 14 87 03 04 06 18\n"
          "  Bytes 2 and 3: damaged, cannot be repaired\n"
          "  Byte 4, bit 4 wrong: 03 must be 13. Data byte: 31\n"
          "  Reason: more than one wrong bit in a codeword\n"
          "  Sent NACK 02 00 02: send segment 0 again\n"
          "Totals") == 0);
    CHECK(m.tell({frameOf(0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 7}), ProblemReport::REFUSED, {1, 0xFE, 1}}).find(
          "  Reason: wrong CRC of the message, place not known\n"
          "  Sent NACK 01 FE 01: send the whole message again\n") != std::string::npos);
    CHECK(m.tell({frameOf(0x101, {9, 0, 0, 0}), ProblemReport::IGNORED, {}}).find(
          "  Ignored, no answer: wrong message ID or size\n") != std::string::npos);
    CHECK(m.tell({frameOf(0, {}), ProblemReport::REFUSED, {6, 0xFE, 9}}).find(
          "Problem: the rest of a message did not come\n"
          "  Reason: nothing new for 2 s\n"
          "  Sent NACK 06 FE 09: send the whole message again\n") == 0);
    CHECK(m.tell({frameOf(0x100, {1, 7, 3, 0, 1, 1, 0, 0}), ProblemReport::REFUSED, {7, 0xFF, 7}}).find(
          ": wait, then try again") != std::string::npos);
}

// Every code, with the largest numbers: no line may need more than the empty buffer.
static void testNeverWaits() {
    Monitor m;
    m.wp4 = {0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0}; m.totals.acceptedSegments = m.totals.crcErrors = 0xFFFFFFFF;
    size_t longest = 0;
    for (int code = 0; code < 256; code++) for (uint8_t seq : {0, 33, 0xFE, 0xFF}) {
        ProblemReport r = {frameOf(0x101, {0xFF, 33, 0x1F, 0xFF, 0x1F, 0xFF, 0x1F, 0xFF}), ProblemReport::REFUSED, {0xFF, seq, (uint8_t)code}};
        const std::string text = m.tell(r);
        for (size_t at = 0, end; (end = text.find('\n', at)) != std::string::npos; at = end + 1)
            if (end - at > longest) longest = end - at;
    }
    CHECK(longest <= 61 && uno.serialWaits == 0);
}

static void testTooMany() {
    Monitor m;
    for (int i = 0; i < 5; i++) m.monitor.add(ONE_BIT);  // all at once
    m.run(300);
    int reports = 0;
    for (size_t at = 0; (at = uno.serial.find("Problem", at)) != std::string::npos; at++) reports++;
    CHECK(reports == 3 && uno.serial.find("not shown 2\n") != std::string::npos);
    CHECK(uno.serial.find("Totals") == uno.serial.rfind("Totals"));  // once, at the end
    for (int i = 0; i < 300; i++) m.monitor.add(ONE_BIT);
    m.run(300); CHECK(uno.serial.find("not shown 255\n") != std::string::npos);
}

int main() {
    testTexts(); testNeverWaits(); testTooMany();
    return report("Module serial_monitor");
}
