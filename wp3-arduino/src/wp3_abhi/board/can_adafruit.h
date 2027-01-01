/*
 * can_adafruit.h: CanPort for the MCP2515, with the Adafruit_MCP2515 library.
 *
 * Responsibilities
 *   - start the chip with the speed and crystal of wp3_config.h
 *   - translate between CanFrame and the library
 * Not here
 *   - anything about the meaning of a frame
 *
 * Tested with the real library source and a simulated MCP2515. It has not run on a board.
 * Source: [WP3 "Configure MCP2515 via SPI and verify CAN module clock/baud settings"]
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#pragma once
#include <Adafruit_MCP2515.h>
#include "../program/interfaces.h"

class CanAdafruit : public CanPort {
public:
    explicit CanAdafruit(Adafruit_MCP2515& chip) : chip_(chip), lastSendFailed_(false) {}

    // False when P-02 or P-03 is not filled in, the chip does not answer, or the library
    // has no setting for this speed and crystal.
    bool begin();

    bool receive(CanFrame& frame) override;

    // WARNING: the library waits here until the frame is sent or the chip reports an error,
    // without a time limit [LIB Adafruit_MCP2515.cpp "while (readRegister(REG_TXBnCTRL(n)) & 0x08)"].
    // A failed frame stays waiting in the chip [DS p.15 "If the message transmission fails, the
    // TXREQ bit will remain set."]. Test this with the bus disconnected
    // [INT "CAN disconnect or Nano restart during transfer"]; the watchdog must cover it.
    bool send(const CanFrame& frame) override;

    uint8_t transmitErrors() override;
    uint8_t receiveErrors() override;
    bool hasError() override { return lastSendFailed_; }  // [P-26]

private:
    Adafruit_MCP2515& chip_;
    bool lastSendFailed_;
};
