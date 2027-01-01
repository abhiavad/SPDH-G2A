// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// TEST STAND-IN for the Arduino SPI class. Bytes go to the simulated MCP2515.
#pragma once
#include <Arduino.h>
#define SPI_MODE0 0
#define SPI_MODE1 1
#define SPI_MODE2 2
#define SPI_MODE3 3
class SPISettings {
public:
    template <class Order> SPISettings(uint32_t, Order, uint8_t) {}
};
class SPIClass {
public:
    void begin() {}
    void beginTransaction(SPISettings) {}
    void endTransaction() {}
    void usingInterrupt(int) {}
    void transfer(void* buffer, size_t length);
};
extern SPIClass SPI;
