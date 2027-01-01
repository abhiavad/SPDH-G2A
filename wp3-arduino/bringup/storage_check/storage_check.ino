// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Storage check on the Arduino Uno R3 [D-01] (WP3 task 4). Needs only the Uno and its USB cable.
// Sources: [WP4 "Measure how long one save takes (expected: up to 0.5 s)"],
// [WP4 "Written on purpose by a person, never automatically"] and, for the order of the steps,
// [WP4-README "How a board uses it"]
// Serial Monitor: 115200 baud. Type one letter and press Enter:
//   s  show the state of the storage memory. Changes nothing.
//   p  prepare it: write the first empty record. ERASES the saved command and reset count.
//   t  save, start and finish one message of 100 characters and time each step.
//      Works only after p with no command since. It ends by preparing the memory again.
// The Uno program needs p once. It never does this by itself, because that could wipe
// a command that was promised to the ground.
//
// The other files in this folder are copies from src/. tests/run_tests.sh compares them.

#include "fdir.h"
#include "uno_eeprom.h"

static UnoEeprom eeprom;
static Fdir fdir(eeprom, NODE_NANO);

static void line(const __FlashStringHelper* name, bool ok) {
  Serial.print(ok ? F("OK    ") : F("FAIL  "));
  Serial.println(name);
}

static void show() {
  uint16_t used = 0;
  // [WP4 "Addresses 0–271 for records, 272–287 for the reset counter"]
  for (int a = 0; a < 288; a++) if (EEPROM.read(a) != 0xFF) used++;
  Serial.print(F("Bytes in use at addresses 0-287: "));
  Serial.println(used);
  switch (fdir.recover()) {
    case ACTION_STOP: Serial.println(F("State: not prepared, or damaged")); break;
    case ACTION_WAIT: Serial.println(F("State: ready, no command saved")); break;
    case ACTION_REPORT_RESULT: Serial.println(F("State: ready, last command finished")); break;
    default: Serial.println(F("State: a command is not finished. p will be refused")); break;
  }
}

static bool prepareMemory() {
  fdir.recover();  // needed first: otherwise an unfinished command is not noticed
  return fdir.provision();
}

static bool timed(const __FlashStringHelper* name, bool ok, unsigned long start) {
  const unsigned long ms = millis() - start;
  line(name, ok);
  Serial.print(F("      ms: "));
  Serial.println(ms);
  return ok;
}

static void test() {
  if (fdir.recover() != ACTION_WAIT) {
    Serial.println(F("First type p. Nothing was changed."));
    return;
  }
  static uint8_t text[MAX_PAYLOAD];
  for (uint8_t i = 0; i < MAX_PAYLOAD; i++) text[i] = '0' + i % 10;
  const uint8_t result[6] = {RESULT_SUCCESS, 0, 0, 100, 0, 0};

  unsigned long start = millis();
  bool ok = fdir.accept(1, TYPE_TEST_DATA, text, MAX_PAYLOAD).ack;
  bool all = timed(F("save the command"), ok, start);
  start = millis();
  ok = fdir.markProcessing(1) == ERR_NONE;
  all = timed(F("save 'started'"), ok, start) && all;
  start = millis();
  ok = fdir.complete(1, result, sizeof(result)) == ERR_NONE;
  all = timed(F("save the result"), ok, start) && all;

  ok = fdir.recover() == ACTION_REPORT_RESULT;
  line(F("read back after a restart"), ok);
  all = all && ok;
  ok = prepareMemory();
  line(F("memory prepared again"), ok);
  Serial.println(all && ok ? F("Passed") : F("NOT passed"));
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("Storage check. Type s (show), p (prepare, erases) or t (test)."));
  show();
}

void loop() {
  if (!Serial.available()) return;
  switch (Serial.read()) {
    case 's': show(); break;
    case 'p': line(F("memory prepared"), prepareMemory()); break;
    case 't': test(); break;
    default: break;  // Enter and unknown letters
  }
}
