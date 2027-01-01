// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "simulated_uno.h"
#include <avr/wdt.h>

SimulatedUno uno;
SimulatedEeprom EEPROM;
SerialPort Serial;
int watchdogTime = 0, watchdogFeeds = 0;
void (*pinListener)(uint8_t pin, uint8_t value) = nullptr;

void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t pin, uint8_t value) {
    if (pinListener) pinListener(pin, value);
    if (pin < 32) uno.pin[pin] = value;
}
int digitalRead(uint8_t pin) { return uno.pin[pin]; }
void attachInterrupt(uint8_t, void (*)(), int) {}
void detachInterrupt(uint8_t) {}
unsigned long millis() { return uno.ms; }
void delay(unsigned long ms) {
    uno.ms += ms;
    if (uno.ms > 100000) throw Stopped();
}
void delayMicroseconds(unsigned int) {}
void yield() {}

// The buffer of the real Serial holds 63 characters. At 115200 baud, 11.52 go out per ms. A line end
// counts as two, as on the Uno.
int SerialPort::availableForWrite() {
    uno.buffered -= (double)(uno.ms - uno.sentMs) * 11.52;
    if (uno.buffered < 0) uno.buffered = 0;
    uno.sentMs = uno.ms;
    return 63 - (int)(uno.buffered + 0.999);
}
size_t SerialPort::write(uint8_t b) {
    uno.serial += (char)b;
    uno.buffered += b == '\n' ? 2 : 1;
    if (availableForWrite() < 0) { uno.serialWaits++; uno.buffered = 63; }
    return 1;
}
