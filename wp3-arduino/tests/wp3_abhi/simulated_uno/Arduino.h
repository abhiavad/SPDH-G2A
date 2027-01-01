// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// TEST STAND-IN for the Arduino functions that the supplied libraries and sketches use.
// Only for tests on a computer. It is not the Arduino core.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t byte;
enum { LOW = 0, HIGH = 1, INPUT = 0, OUTPUT = 1, DEC = 10, HEX = 16 };
#ifdef __AVR__
#define LSBFIRST 0
#define MSBFIRST 1
extern volatile uint8_t fakePort;
#define digitalPinToPort(p) (p)
#define digitalPinToBitMask(p) (1)
#define portOutputRegister(p) (&fakePort)
#define portInputRegister(p) (&fakePort)
#else
enum BitOrder { LSBFIRST, MSBFIRST };
#endif
#define digitalPinToInterrupt(p) (p)
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
int digitalRead(uint8_t pin);
void attachInterrupt(uint8_t n, void (*f)(), int mode);
void detachInterrupt(uint8_t n);
unsigned long millis();
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
void yield();
#define F(s) (s)
typedef char __FlashStringHelper;
class Print {
public:
    virtual size_t write(uint8_t b) = 0;
    virtual size_t write(const uint8_t* b, size_t n) { size_t k = 0; while (n--) k += write(*b++); return k; }
    size_t print(const char* s) { return write((const uint8_t*)s, strlen(s)); }
    size_t print(char c) { return write((uint8_t)c); }
    size_t print(int v, int base) { return print((unsigned long)v, base); }
    size_t print(long v, int base) { return print((unsigned long)v, base); }
    size_t print(unsigned long v, int base) {
        char t[12]; int i = 11; t[i] = 0;
        do { t[--i] = "0123456789ABCDEF"[v % base]; v /= base; } while (v);
        return print(&t[i]);
    }
    size_t println(int v, int base) { return print(v, base) + println(); }
    size_t println(long v, int base) { return print(v, base) + println(); }
    size_t println(unsigned long v, int base) { return print(v, base) + println(); }
    size_t println(const char* s) { return print(s) + println(); }
    size_t println() { return print("\n"); }
};
class Stream : public Print {
public:
    virtual int available() = 0;
    virtual int read() = 0;
    virtual int peek() = 0;
    void setTimeout(unsigned long) {}
};
class SerialPort : public Stream {
public:
    void begin(unsigned long) {}
    operator bool() { return true; }
    using Print::write;
    size_t write(uint8_t b) override;
    const char* typed = "";  // letters typed in the Serial Monitor
    int available() override { return *typed != 0; }
    int read() override { return *typed ? *typed++ : -1; }
    void flush() {}
    int availableForWrite();
    int peek() override { return -1; }
};
extern SerialPort Serial;
