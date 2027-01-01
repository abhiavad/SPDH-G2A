// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "../program/wp3_config.h"
#if WP3_CAN_CHECK
#include "can_check.h"
#include "../board/serial_text.h"
#include "usb_text.h"

bool checkLoopback(Adafruit_MCP2515& chip, CanPort& can) {
    // The ID is our heartbeat, the data is an own choice.
    const CanFrame sent = {icd::ID_HEARTBEAT_NANO, 1, {0x5A, 0, 0, 0, 0, 0, 0, 0}};
    CanFrame back;
    // [LIB Adafruit_MCP2515.cpp "writeRegister(REG_CANCTRL, 0x40);"]
    bool ok = chip.loopback() && can.send(sent);
    delay(10);
    ok = ok && can.receive(back) && back.id == sent.id && back.dlc == 1 && back.data[0] == sent.data[0];
    ok = ok && chip.wakeup();  // wakeup() selects normal mode
    printResult(F("Step 1: loopback inside the chip"), ok);
    if (ok) Serial.println(F("Step 2: listening to the bus."));
    return ok;
}

void printBusFrames(CanPort& can) {
    CanFrame frame;
    if (can.receive(frame)) printFrame('>', frame);
}
#endif
