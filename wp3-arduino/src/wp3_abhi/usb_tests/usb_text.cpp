// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "usb_text.h"

void printResult(const __FlashStringHelper* name, bool ok) {
    Serial.print(ok ? F("OK    ") : F("FAIL  "));
    Serial.println(name);
}

void printTotal(uint8_t passed, uint8_t of) {
    Serial.print(F("Passed "));
    Serial.print(passed, DEC);
    Serial.print(F(" of "));
    Serial.println(of, DEC);
}

void printNumber(const __FlashStringHelper* name, long number) {
    Serial.print(name);
    Serial.println(number, DEC);
}

void printFrame(char direction, const CanFrame& frame) {
    Serial.print(direction);
    Serial.print(F(" "));
    Serial.print(frame.id, HEX);
    for (uint8_t i = 0; i < frame.dlc; i++) {
        Serial.print(frame.data[i] < 0x10 ? F(" 0") : F(" "));
        Serial.print(frame.data[i], HEX);
    }
    Serial.println();
}
