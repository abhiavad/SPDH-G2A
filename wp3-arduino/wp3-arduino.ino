/*
 * WP3 program for the Arduino Uno R3 [D-01], version 0.9. Start with README.md.
 *
 * This sketch only creates the modules and connects them:
 *   chip, can          CAN module           src/can_adafruit
 *                      or, for the USB test, src/usb_partner instead [P-29]
 *   output             demo output, D4      src/output_pin.h
 *   eeprom, storage    Lucho's WP4 code     src/uno_eeprom.h, src/wp4_store
 *   node               the program itself   src/uno_node
 *
 * The storage memory must be prepared once with bringup/storage_check. Until then every
 * command is refused with NACK 0D [WP4 "Is my memory damaged? | Refuse: 0x0D"].
 *
 * Comments in square brackets name the source of a value or rule. SOURCES.md explains them.
 *
 * Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
 */
#include "src/wp3_config.h"
#if WP3_USB_TEST
#include "src/usb_partner.h"
#else
#include <Adafruit_MCP2515.h>
#include "src/can_adafruit.h"
#endif
#include "src/output_pin.h"
#include "src/uno_eeprom.h"
#include "src/uno_node.h"
#include "src/watchdog.h"
#include "src/wp4_store.h"

// ==========================================================
// MODULES
// ==========================================================

#if WP3_USB_TEST
UsbPartner can;  // plays the STM32, no CAN module needed [P-29]
#else
Adafruit_MCP2515 chip(cfg::PIN_CAN_CS);
CanAdafruit can(chip);
#endif
OutputPin output(cfg::PIN_OUTPUT_0);
UnoEeprom eeprom;
Wp4Store storage(eeprom);
UnoNode node(can, storage, output);

// ==========================================================
// START-UP
// ==========================================================

void setup() {
  startWatchdog();  // [P-28]
  Serial.begin(cfg::USB_TEXT_BAUD);
  output.begin();

  // Without storage the program goes on, so that the STM32 gets heartbeats and a reason.
  if (!storage.begin()) {
    Serial.println(F("Storage is damaged or not prepared. See bringup/storage_check."));
  }

  // [P-23] PROVISIONAL. Without CAN the program stops here. Why: own choice. No heartbeat is sent,
  // so the STM32 notices [ICD 3.1 "Heartbeat from the other board | 3 s"] and may reset this board
  // [ARCH "STM32 may reset the Nano"]. The watchdog is kept quiet: each restart writes the reset
  // counter, and the EEPROM wears out [AVR p.20 "The EEPROM has an endurance of at least 100,000
  // write/erase cycles."]. Who decides: Abhi.
  if (!can.begin()) {
    Serial.println(F("CAN start failed. Check P-01 to P-03 in src/wp3_config.h and the wiring."));
    while (1) {
      feedWatchdog();
      delay(10);
    }
  }

#if WP3_USB_TEST
  can.connect(node.faults());
#endif
  node.begin(millis());
}

// ==========================================================
// MAIN LOOP
// ==========================================================

void loop() {
  feedWatchdog();

#if WP3_USB_TEST
  can.poll(millis());
#elif WP3_FAULT_INJECTION
  if (Serial.available()) node.faults().armByDigit((char)Serial.read());  // [P-10]
#endif

  const unsigned long start = millis();
  node.poll(start);

#if WP3_USB_TEST
  can.loopTook(millis() - start);
#endif
}
