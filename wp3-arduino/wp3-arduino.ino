/*
 * WP3 program for the Arduino Uno R3 [D-01]. Start with README.md.
 *
 * This sketch only creates the modules and connects them. WP3_BUILD in wp3_config.h chooses what is
 * built: the real program, the USB tests or the CAN check [P-29].
 *
 * The storage memory must be prepared once with the USB tests, letter p. Until then every command is
 * refused with NACK 0D [WP4 "Is my memory damaged? | Refuse: 0x0D"].
 *
 * Comments in square brackets name the source of a value or rule. SOURCES.md explains them.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#include "src/wp3_abhi/program/wp3_config.h"
#if WP3_USB_TEST
#include "src/wp3_abhi/usb_tests/usb_tests.h"
#else
#include <Adafruit_MCP2515.h>
#include "src/wp3_abhi/board/can_adafruit.h"
#endif
#if WP3_CAN_CHECK
#include "src/wp3_abhi/usb_tests/can_check.h"
#endif
#include "src/wp3_abhi/board/output_pin.h"
#include "src/wp3_abhi/board/serial_monitor.h"
#include "src/wp3_abhi/board/uno_eeprom.h"
#include "src/wp3_abhi/board/watchdog.h"
#include "src/wp3_abhi/program/uno_node.h"
#include "src/wp3_abhi/program/wp4_store.h"

// ==========================================================
// MODULES
// ==========================================================

#if WP3_USB_TEST
UsbTests can;  // plays the STM32, no CAN module needed
#else
Adafruit_MCP2515 chip(cfg::PIN_CAN_CS);
CanAdafruit can(chip);
#endif
OutputPin output(cfg::PIN_OUTPUT_0);
UnoEeprom eeprom;
Wp4Store storage(eeprom);
SerialMonitor monitor;
UnoNode node(can, storage, output, monitor);

// ==========================================================
// START-UP
// ==========================================================

// The watchdog is kept quiet: each restart writes the reset counter, and the EEPROM wears out
// [AVR p.20 "The EEPROM has an endurance of at least 100,000 write/erase cycles."].
void stopHere() {
  while (1) {
    feedWatchdog();
    delay(10);
  }
}

void setup() {
  startWatchdog();  // [P-28]
  Serial.begin(cfg::USB_TEXT_BAUD);
  output.begin();

  // [P-23] Without CAN the program stops here. Why: own choice. No heartbeat is sent, so the STM32
  // notices [ICD 3.1 "Heartbeat from the other board | 3 s"] and may reset this board
  // [ARCH "STM32 may reset the Nano"].
  if (!can.begin()) {
    Serial.println(F("CAN start failed. Check P-01 to P-03 in wp3_config.h and the wiring."));
    stopHere();
  }

#if WP3_CAN_CHECK
  if (!checkLoopback(chip, can)) stopHere();
#else
  // Without storage the program goes on, so that the STM32 gets heartbeats and a reason.
  if (!storage.begin()) {
    Serial.println(F("Storage is damaged or not prepared. See \"On the Uno\" in README.md."));
  }
#if WP3_USB_TEST
  can.connect(node.faults(), eeprom, monitor);
#endif
  node.begin(millis());
#endif
}

// ==========================================================
// MAIN LOOP
// ==========================================================

void loop() {
  feedWatchdog();

#if WP3_CAN_CHECK
  printBusFrames(can);
#else
#if WP3_USB_TEST
  can.poll(millis());
#elif WP3_FAULT_INJECTION
  if (Serial.available()) node.faults().armByDigit((char)Serial.read());  // [P-10]
#endif

  const unsigned long start = millis();
  node.poll(start);
  monitor.printLine(node.diagnostics());

#if WP3_USB_TEST
  can.loopTook(millis() - start);
#endif
#endif
}
