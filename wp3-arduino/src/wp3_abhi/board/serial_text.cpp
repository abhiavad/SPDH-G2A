// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "serial_text.h"

void printByte(uint8_t value) {
    if (value < 0x10) Serial.print('0');
    Serial.print(value, HEX);
}

void printFrame(char before, const CanFrame& frame) {
    Serial.print(before);
    Serial.print(' ');
    Serial.print(frame.id, HEX);
    for (uint8_t i = 0; i < frame.dlc; i++) {
        Serial.print(' ');
        printByte(frame.data[i]);
    }
    Serial.println();
}
