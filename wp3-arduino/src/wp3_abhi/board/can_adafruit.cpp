// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "../program/wp3_config.h"
#if !WP3_USB_TEST  // the USB tests need no CAN library [P-29]
#include "can_adafruit.h"
#include <SPI.h>

// Outside the 11 bits of an identifier, so no part of the program accepts it. [OWN]
static const uint16_t ID_UNUSABLE = 0xFFFF;

// Reading an error counter of the chip [P-11]:
// [DS p.49 "TEC: TRANSMIT ERROR COUNTER REGISTER (ADDRESS: 1Ch)"],
// [DS p.49 "REC: RECEIVE ERROR COUNTER REGISTER (ADDRESS: 1Dh)"] and
// [DS p.67 "Reads data from the register beginning at selected address."] with code 0000 0011.
static const uint8_t  MCP2515_READ   = 0x03;
static const uint8_t  MCP2515_TEC    = 0x1C;
static const uint8_t  MCP2515_REC    = 0x1D;
// [LIB Adafruit_MCP2515.cpp "new Adafruit_SPIDevice(cspin, 10e6, SPI_BITORDER_MSBFIRST, SPI_MODE0"]
static const uint32_t MCP2515_SPI_HZ = 10000000UL;

// Stops when [P-02] or [P-03] is not filled in. The crystal must be set before begin(), which
// uses it: [LIB Adafruit_MCP2515.cpp "CNF_MAPPER[i].clockFrequency == _clockFrequency"]
bool CanAdafruit::begin() {
    if (cfg::PIN_CAN_CS == cfg::PIN_NOT_SET || cfg::MCP2515_CLOCK_HZ == 0) return false;
    chip_.setClockFrequency(cfg::MCP2515_CLOCK_HZ);
    return chip_.begin(cfg::CAN_BITRATE_BPS) != 0;
}

bool CanAdafruit::receive(CanFrame& frame) {
    // parsePacket() returns the data length [LIB Adafruit_MCP2515.cpp "return _rxDlc;"]. That is 0
    // both for "no frame" and for a frame without data, such as [ICD 3.3 "0x102 | STATUS_REQ | 0"].
    // packetId() tells them apart: without a frame it is -1 [LIB Adafruit_MCP2515.cpp "_rxId = -1;"].
    chip_.parsePacket();
    const long id = chip_.packetId();
    if (id < 0) return false;

    // [ICD 3.1 "Classical CAN, 11-bit identifiers"]: other frames get an ID that nobody accepts,
    // so that the caller can go on with the next frame.
    const bool usable = !chip_.packetExtended() && !chip_.packetRtr();
    frame.id = usable ? (uint16_t)id : ID_UNUSABLE;
    frame.dlc = 0;
    for (uint8_t i = 0; i < icd::MAX_FRAME_SIZE; i++) frame.data[i] = 0;
    while (chip_.available() && frame.dlc < icd::MAX_FRAME_SIZE) {
        frame.data[frame.dlc++] = (uint8_t)chip_.read();
    }
    return true;
}

// endPacket() gives 0 when the chip reports an error:
// [LIB Adafruit_MCP2515.cpp "return (readRegister(REG_TXBnCTRL(n)) & 0x70) ? 0 : 1;"]
bool CanAdafruit::send(const CanFrame& frame) {
    chip_.beginPacket(frame.id);
    for (uint8_t i = 0; i < frame.dlc; i++) chip_.write(frame.data[i]);
    lastSendFailed_ = (chip_.endPacket() == 0);
    return !lastSendFailed_;
}

// [P-11] Reads one register. [DS p.65 "The READ instruction is started by lowering the CS pin."]
// Then the instruction and the address go out, and the value comes back in the third byte.
// [DS p.65 "The READ operation is terminated by raising the CS pin (Figure 12-2)."]
static uint8_t readRegister(uint8_t address) {
    if (!cfg::READ_CAN_ERROR_COUNTERS) return 0;
    uint8_t bytes[3] = {MCP2515_READ, address, 0};
    SPI.beginTransaction(SPISettings(MCP2515_SPI_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(cfg::PIN_CAN_CS, LOW);
    SPI.transfer(bytes, sizeof(bytes));
    digitalWrite(cfg::PIN_CAN_CS, HIGH);
    SPI.endTransaction();
    return bytes[2];
}

// [P-11]
uint8_t CanAdafruit::transmitErrors() { return readRegister(MCP2515_TEC); }

// [P-11]
uint8_t CanAdafruit::receiveErrors() { return readRegister(MCP2515_REC); }

#endif
