// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "serial_monitor.h"
#include <Arduino.h>
#include <string.h>
#include "../../wp2_jos/codec.h"
#include "serial_text.h"

// The buffer of Serial when it is empty [CORE HardwareSerial.h "#define SERIAL_TX_BUFFER_SIZE 64"]; one
// place always stays free. No line below is longer, with its two characters for the line end.
static const int EMPTY_BUFFER = 63;

// ==========================================================
// WHAT AND WHEN
// ==========================================================

void SerialMonitor::add(const ProblemReport& report) {
    if (count_ == cfg::MONITOR_REPORTS) {
        if (leftOut_ != 255) leftOut_++;
        return;
    }
    reports_[count_++] = report;
}

void SerialMonitor::printLine(const Diagnostics& totals) {
    if (count_ == 0 && line_ < TOTALS) return;               // nothing to tell
    if (Serial.availableForWrite() < EMPTY_BUFFER) return;  // the last line is still going out
    if (line_ < TOTALS) {
        printReport(reports_[0]);
    } else if (line_ == TOTALS) {
        Serial.print(F("Totals: accepted segments "));
        Serial.print((unsigned long)totals.acceptedSegments, DEC);
        Serial.print(F(", repaired "));
        Serial.println((unsigned long)totals.counters.fecCorrected, DEC);
    } else {
        Serial.print(F("  refused "));
        Serial.print((unsigned long)totals.counters.faultyMessages, DEC);
        Serial.print(F(", wrong CRC "));
        Serial.print((unsigned long)totals.crcErrors, DEC);
        Serial.print(F(", not shown "));
        Serial.println(leftOut_, DEC);
    }
    nextLine();
}

void SerialMonitor::nextLine() {
    line_++;
    if (line_ == TOTALS) {
        // This report is done. The totals come after the last one.
        count_--;
        memmove(&reports_[0], &reports_[1], count_ * sizeof(ProblemReport));
        if (count_ > 0) line_ = RECEIVED;
    }
    if (line_ > TOTALS_2) line_ = RECEIVED;
}

// ==========================================================
// THE LINES OF ONE REPORT
// ==========================================================

static void printReceived(const CanFrame& frame) {
    if (frame.id == 0) {
        Serial.println(F("Problem: the rest of a message did not come"));
        return;
    }
    Serial.print(F("Problem in frame"));
    printFrame(':', frame);
}

// Looks at one codeword again, with Jos's code. Three or more wrong bits can look like one: then the line
// names the wrong bit, and the CRC of the message finds it. [ICD 3.5 "Repairs one wrong bit, detects two"]
static void printCodeword(const CanFrame& frame, uint8_t number) {
    const uint8_t at = (uint8_t)(icd::DATA_HEADER + icd::CODEWORD_SIZE * number);
    if (frame.id != icd::ID_TC_DATA || at + 1 >= frame.dlc) return;
    const uint16_t word = (uint16_t)((uint16_t)frame.data[at] << 8 | frame.data[at + 1]);
    uint8_t value = 0;
    const codec::HammingStatus status = codec::hamming_decode(word, value);
    if (status == codec::HammingStatus::OK) return;
    if (status == codec::HammingStatus::UNCORRECTABLE) {
        Serial.print(F("  Bytes "));
        Serial.print(at, DEC);
        Serial.print(F(" and "));
        Serial.print(at + 1, DEC);
        Serial.println(F(": damaged, cannot be repaired"));
        return;
    }
    const uint16_t right = codec::hamming_encode(value);
    uint8_t bit = 0;
    while ((word ^ right) >> bit != 1) bit++;
    const uint8_t place = bit < 8 ? at + 1 : at;  // high byte first
    Serial.print(F("  Byte "));
    Serial.print(place, DEC);
    Serial.print(F(", bit "));
    Serial.print(bit % 8, DEC);
    Serial.print(F(" wrong: "));
    printByte(frame.data[place]);
    Serial.print(F(" must be "));
    printByte((uint8_t)(bit < 8 ? right : right >> 8));
    Serial.print(F(". Data byte: "));
    printByte(value);
    Serial.println();
}

// The names of [ICD 3.5 "Error codes"]. [OWN] Printed here and not returned: for a switch that only returns
// texts the compiler makes a table of 42 bytes in RAM.
static void printReason(uint8_t error) {
    Serial.print(F("  Reason: "));
    switch (error) {
        case icd::ERR_CRC:             Serial.println(F("wrong CRC of the message, place not known")); return;
        case icd::ERR_HAMMING:         Serial.println(F("more than one wrong bit in a codeword")); return;
        case icd::ERR_SEQUENCE:        Serial.println(F("not the segment that was expected")); return;
        case icd::ERR_LENGTH:          Serial.println(F("wrong length")); return;
        case icd::ERR_VERSION:         Serial.println(F("wrong version")); return;
        case icd::ERR_FLAGS:           Serial.println(F("wrong flags")); return;
        case icd::ERR_COMMAND:         Serial.println(F("arrived well, but unknown command")); return;
        case icd::ERR_CHARACTER:       Serial.println(F("arrived well, but character not allowed")); return;
        case icd::ERR_PARAMETER:       Serial.println(F("arrived well, but parameter not allowed")); return;
        case icd::ERR_BUSY:            Serial.println(F("another message is still coming in")); return;
        case icd::ERR_MESSAGE_TIMEOUT: Serial.println(F("nothing new for 2 s")); return;
        default:                       Serial.println(F("see the code in the NACK"));
    }
}

// What the STM32 is asked to do: [ICD 3.1 "Which errors may we retry?"]
static void printAnswer(const uint8_t* nack) {
    Serial.print(F("  Sent NACK"));
    for (uint8_t i = 0; i < icd::REPLY_SIZE; i++) {
        Serial.print(' ');
        printByte(nack[i]);
    }
    const uint8_t seq = nack[1];
    switch (nack[2]) {
        case icd::ERR_CRC:
        case icd::ERR_HAMMING:
        case icd::ERR_SEQUENCE:
        case icd::ERR_MESSAGE_TIMEOUT:
            if (seq == icd::SEQ_START || seq == icd::SEQ_MESSAGE) {
                Serial.println(F(": send the whole message again"));
                return;
            }
            Serial.print(F(": send segment "));
            Serial.print(seq, DEC);
            Serial.println(F(" again"));
            return;
        case icd::ERR_BUSY: Serial.println(F(": wait, then try again")); return;
        default:            Serial.println(F(": refused"));
    }
}

void SerialMonitor::printReport(const ProblemReport& report) {
    switch (line_) {
        case RECEIVED:
            printReceived(report.received);
            break;
        case CODEWORD_1:
        case CODEWORD_2:
        case CODEWORD_3:
            printCodeword(report.received, (uint8_t)(line_ - CODEWORD_1));
            break;
        case REASON:
            if (report.outcome == ProblemReport::REFUSED) printReason(report.nack[2]);
            break;
        default:
            if (report.outcome == ProblemReport::REFUSED) printAnswer(report.nack);
            if (report.outcome == ProblemReport::REPAIRED) Serial.println(F("  Repaired. Nothing has to be sent again"));
            if (report.outcome == ProblemReport::IGNORED) Serial.println(F("  Ignored, no answer: wrong message ID or size"));
    }
}
