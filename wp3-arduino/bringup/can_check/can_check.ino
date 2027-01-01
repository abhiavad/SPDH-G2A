// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// CAN bring-up check for the Uno (WP3 task 1). Not part of the Uno program.
// Step 1: loopback inside the MCP2515. Checks the SPI wiring and the CS pin. No bus needed.
// Step 2: prints every frame from the bus. Checks speed, crystal value and transceiver.
//
// Tested with the real library source and a simulated MCP2515. NOT run on a board.
// It uses only functions that appear in the supplied Adafruit library and its examples.
// Source of the check: [WP3 "Configure MCP2515 via SPI and verify CAN module clock/baud settings,
// transceiver and pins."]

#include <Adafruit_MCP2515.h>

// Fill in CRYSTAL_HZ from the crystal on the real module, not from a shop page.
// Then copy it to src/wp3_config.h (P-02).
#ifndef CS_PIN
#define CS_PIN       10          // [P-03] [DX "CS | D10"]
#endif
#ifndef CRYSTAL_HZ
#define CRYSTAL_HZ   0L          // [P-02] 8000000L or 16000000L, from the crystal
#endif
#define CAN_BAUDRATE 125000L     // [P-01] [ICD 3.1 "125 kbit/s"]; the STM32 code uses 500000

#if CS_PIN < 0
#error "Fill in CS_PIN first."
#endif

Adafruit_MCP2515 mcp(CS_PIN);

void stopWith(const char* text) {
  Serial.println(text);
  while (1) delay(10);
}

void setup() {
  Serial.begin(115200);
  while (!Serial) delay(10);

  mcp.setClockFrequency(CRYSTAL_HZ);
  if (!mcp.begin(CAN_BAUDRATE)) stopWith("FAIL: no answer from the chip, or CRYSTAL_HZ not filled in.");
  // [LIB Adafruit_MCP2515.cpp "writeRegister(REG_CANCTRL, 0x40);"]
  if (!mcp.loopback()) stopWith("FAIL: loopback mode refused.");

  mcp.beginPacket(0x301);  // the ID is our heartbeat, the data is an own choice [OWN]
  mcp.write(0x5A);
  if (!mcp.endPacket()) stopWith("FAIL: loopback frame not sent.");
  delay(10);
  if (mcp.parsePacket() != 1 || mcp.packetId() != 0x301 || mcp.read() != 0x5A) {
    stopWith("FAIL: loopback frame not received correctly.");
  }
  Serial.println("Step 1 OK: loopback. Now listening to the bus.");

  if (!mcp.wakeup()) stopWith("FAIL: normal mode refused.");  // wakeup() selects normal mode
}

void loop() {
  mcp.parsePacket();
  if (mcp.packetId() < 0) return;
  Serial.print("id 0x");
  Serial.print(mcp.packetId(), HEX);
  Serial.print(" data");
  while (mcp.available()) {
    Serial.print(' ');
    Serial.print(mcp.read(), HEX);
  }
  Serial.println();
}
