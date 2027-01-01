// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Simulated Uno: its pins, clock and Serial Monitor. Arduino.h, EEPROM.h and avr/ declare the
// functions that the sketch calls.
#pragma once
#include <Arduino.h>
#include <EEPROM.h>
#include <string>

struct SimulatedUno {
    std::string serial;               // everything printed to Serial
    double buffered = 0;              // characters that Serial still has to send
    unsigned long sentMs = 0;
    int serialWaits = 0;              // times that the program had to wait for Serial
    unsigned long ms = 0;
    uint8_t pin[32] = {0};
};
extern SimulatedUno uno;
extern void (*pinListener)(uint8_t pin, uint8_t value);  // a simulated chip on the pins
struct Stopped {};                    // thrown when a sketch waits in delay() for 100 s
