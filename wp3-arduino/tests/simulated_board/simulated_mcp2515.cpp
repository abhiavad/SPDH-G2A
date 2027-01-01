// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "simulated_mcp2515.h"
#include <Arduino.h>
#include <SPI.h>

SimulatedChip sim;
SerialPort Serial;
SPIClass SPI;

void SimulatedChip::put(int n, const CanFrame& f) {
    uint8_t* r = &reg[0x61 + n * 0x10];
    r[0] = (uint8_t)(f.id >> 3);
    r[1] = (uint8_t)(f.id << 5);
    r[4] = f.dlc;
    for (int i = 0; i < 8; i++) r[5 + i] = f.data[i];
    reg[0x2C] |= (uint8_t)(1 << n);
}

void SimulatedChip::deliver() {
    for (int n = 0; n < 2 && !onBus.empty(); n++) {
        if (reg[0x2C] & (1 << n)) continue;
        put(n, onBus.front());
        onBus.pop_front();
    }
}

void SimulatedChip::store(uint8_t a, uint8_t v) {
    if (a >= 128) return;
    reg[a] = v;
    if (a == 0x30 && (v & 0x08)) {  // send request, transmit buffer 0
        if (bus == REPORTS_ERROR && reg[0x0F] == 0x00) { reg[0x30] |= 0x10; return; }
        CanFrame f = {(uint16_t)((reg[0x31] << 3) | (reg[0x32] >> 5)), reg[0x35], {0}};
        for (int i = 0; i < 8; i++) f.data[i] = reg[0x36 + i];
        if (reg[0x0F] == 0x40) put(0, f); else sent.push_back(f);
        reg[0x30] = 0;
        reg[0x2C] |= 0x04;
    }
    if (a == 0x0F && (v & 0x10) && (reg[0x30] & 0x08)) reg[0x30] = 0x50;  // aborted
}

void SimulatedChip::select(bool on) {
    selected_ = on;
    bytes_.clear();
}

uint8_t SimulatedChip::transfer(uint8_t in) {
    if (!present || !selected_) return 0xFF;
    bytes_.push_back(in);
    const size_t n = bytes_.size();
    if (bytes_[0] == 0xC0) { memset(reg, 0, sizeof(reg)); reg[0x0F] = 0x80; return 0; }
    if (bytes_[0] == 0x03 && n == 3) return bytes_[1] < 128 ? reg[bytes_[1]] : 0;
    if (bytes_[0] == 0x02 && n == 3) store(bytes_[1], in);
    if (bytes_[0] == 0x05 && n == 4) {
        const uint8_t a = bytes_[1], mask = bytes_[2];
        if (a < 128) store(a, (uint8_t)((reg[a] & ~mask) | (in & mask)));
    }
    return 0;
}

void SPIClass::transfer(void* buffer, size_t length) {
    uint8_t* b = (uint8_t*)buffer;
    for (size_t i = 0; i < length; i++) b[i] = sim.transfer(b[i]);
}
void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t pin, uint8_t value) {
    if (pin == sim.csPin) sim.select(value == LOW);
    if (pin < 32) sim.pin[pin] = value;
}
int digitalRead(uint8_t pin) { return sim.pin[pin]; }
void attachInterrupt(uint8_t, void (*)(), int) {}
void detachInterrupt(uint8_t) {}
unsigned long millis() { return sim.ms; }
void delay(unsigned long ms) {
    sim.ms += ms;
    if (sim.ms > 100000) throw Stopped();
}
void delayMicroseconds(unsigned int) {}
void yield() {}
size_t SerialPort::write(uint8_t b) { sim.serial += (char)b; return 1; }
