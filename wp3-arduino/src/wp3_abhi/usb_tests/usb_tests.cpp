// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "../program/wp3_config.h"
#if WP3_USB_TEST
#include "usb_tests.h"
#include "../board/serial_text.h"
#include "codec_check.h"
#include "storage_check.h"
#include "usb_text.h"

// ==========================================================
// THE SERIES
// ==========================================================

// [INT "Verification matrix"] gives the V-numbers. V-tests that need real CAN or both boards
// are not passed by this series: README.md says what is covered only partly.
static const uint8_t TEST_COUNT = 23;

UsbTests::Test UsbTests::testNumber(uint8_t number) {
    switch (number) {
        // Commands: [INT "Normal short / 100-character command"]
        case 1:  return {F("PING"), PING, NEW_ID, 0, 0, 0, false};
        case 2:  return {F("SET_OUTPUT on, D4 is high"), OUTPUT_ON, NEW_ID, 0, 0, 0, false};
        case 3:  return {F("GET_OUTPUT says on"), GET_OUTPUT, NEW_ID, 0, 0, 0, false};
        case 4:  return {F("SET_OUTPUT off, D4 is low"), OUTPUT_OFF, NEW_ID, 0, 0, 0, false};
        case 5:  return {F("GET_STATUS"), GET_STATUS, NEW_ID, 0, 0, 0, false};
        case 6:  return {F("Text of 100 characters, CRC E331"), TEXT_100, NEW_ID, 0, 0, 0, false};
        // Repeats: [INT "Duplicate acknowledged without executing again; result recovered."]
        case 7:  return {F("Same message again: saved result"), TEXT_100, SAME_ID, 0, STORED_TWICE, 0, false};
        case 8:  return {F("RESULT_REQ: saved result"), ASK_RESULT, SAME_ID, 0, 0, 0, false};
        // Damaged on the way: [INT "Single-bit, double-bit, CRC errors"]
        case 9:  return {F("STM32 frame with 1 wrong bit: repaired"), GET_OUTPUT, NEW_ID, 'b', 0, 0, false};
        case 10: return {F("2 wrong bits: NACK 02, sent again"), GET_OUTPUT, NEW_ID, 'd', SENT_AGAIN, icd::ERR_HAMMING, false};
        case 11: return {F("Wrong CRC: NACK 01, sent again"), GET_OUTPUT, NEW_ID, 'c', SENT_AGAIN, icd::ERR_CRC, false};
        case 12: return {F("Wrong segment number: NACK 03, sent again"), GET_OUTPUT, NEW_ID, 's', SENT_AGAIN, icd::ERR_SEQUENCE, false};
        case 13: return {F("Wrong message ID: ignored, sent again"), GET_OUTPUT, NEW_ID, 'm', SENT_AGAIN, 0, false};
        // Lost on the way: [INT "V-03/04"]
        case 14: return {F("Fault 4, lost segment: retry"), GET_OUTPUT, NEW_ID, '4', SENT_AGAIN, 0, false};
        case 15: return {F("Fault 5, lost ACK: not added twice"), TEXT_100, NEW_ID, '5', SENT_AGAIN | DUPLICATE_ACK, 0, false};
        case 16: return {F("Fault 6, lost ACK_STORED: not done twice"), GET_OUTPUT, NEW_ID, '6', SENT_AGAIN | STORED_TWICE, 0, false};
        // Refusals: the codes of [ICD 3.5 "Error codes"]
        case 17: return {F("Half a message: NACK 09 after 2 s"), ONLY_START, NEW_ID, 0, 0, icd::ERR_MESSAGE_TIMEOUT, true};
        case 18: return {F("Unknown command: NACK 06"), UNKNOWN_COMMAND, NEW_ID, 0, 0, icd::ERR_COMMAND, true};
        case 19: return {F("Text with a space: NACK 0A"), BAD_CHARACTER, NEW_ID, 0, 0, icd::ERR_CHARACTER, true};
        case 20: return {F("Old ID: NACK 16"), PING, OLD_ID, 0, 0, icd::ERR_UNKNOWN_ID, true};
        case 21: return {F("Same ID, other command: NACK 13"), PING, SAME_ID, 0, 0, icd::ERR_ID_CONFLICT, true};
        // Telemetry: [INT "Status request / missing heartbeat"]
        case 22: return {F("GET_FAULT_COUNTERS: repair is counted"), GET_COUNTERS, NEW_ID, 0, 0, 0, false};
        default: return {F("STATUS_REQ: both reports show the repair"), ASK_STATUS, NEW_ID, 0, 0, 0, false};
    }
}

// ==========================================================
// LETTERS
// ==========================================================

UsbTests::UsbTests()
    : faults_(0), memory_(0), monitor_(0), longestLoop_(0), showFrames_(false), freeze_(NO_FREEZE), test_(),
      running_(false), finished_(false), ok_(false), number_(0), passed_(0), testMs_(0) {}

static void help() {
    Serial.println(F("USB tests. No CAN is used. Type one letter and press Enter:"));
    Serial.println(F("  c  check Hamming and CRC-16"));
    Serial.println(F("  s  show the storage memory. Changes nothing"));
    Serial.println(F("  p  prepare it. ERASES the saved command and the reset count"));
    Serial.println(F("  t  time the saves. Only after p. It prepares the memory again"));
    Serial.println(F("  a  run the whole program through all tests, about 10 s"));
    Serial.println(F("  w  hang after 'saved'. The watchdog must restart the Uno"));
    Serial.println(F("  x  hang after 'started'. The same"));
    Serial.println(F("  v  show or hide every frame"));
}

bool UsbTests::begin() {
    help();
    return true;
}

// Without feeding, the watchdog restarts the board.
static void hang(const __FlashStringHelper* reason) {
    Serial.print(reason);
    Serial.println(F(" Restart in about 4 s."));
    Serial.flush();
    while (true) delay(10);
}

void UsbTests::readLetter() {
    if (!Serial.available()) return;
    const char letter = (char)Serial.read();
    if (letter == '\n' || letter == '\r') return;
    if (letter == 'v') {
        showFrames_ = !showFrames_;
        Serial.println(showFrames_ ? F("Frames: shown") : F("Frames: hidden"));
        return;
    }
    if (running_) return;  // still busy
    switch (letter) {
        case 'c':
            checkCodec();
            break;
        case 's':
            showStorage(*memory_);
            break;
        case 'p':
            prepareStorage(*memory_);
            hang(F("The program must read the memory again."));
            break;
        case 't':
            if (timeStorage(*memory_)) hang(F("The program must read the memory again."));
            break;
        case 'a':
            if (!canStart()) break;
            passed_ = 0;
            longestLoop_ = 0;
            number_ = 1;
            startTest(testNumber(1));
            break;
        case 'w':
        case 'x':
            if (!canStart()) break;
            freeze_ = (letter == 'w') ? FREEZE_STORED : FREEZE_STARTED;
            startTest(testNumber(2));  // SET_OUTPUT on: D4 shows whether it was done after the restart
            break;
        default:
            help();
    }
}

bool UsbTests::canStart() {
    if (!heartbeatSeen_) {
        Serial.println(F("No heartbeat yet. Wait 1 s and type the letter again."));
        return false;
    }
    if (health_ == icd::HEALTH_ERROR) {
        Serial.println(F("Storage is not prepared. Type p."));
        return false;
    }
    if (lastId_ != icd::MSG_ID_NONE && lastId_ > 0xE0) {
        Serial.println(F("IDs are almost used up. Type p."));
        return false;
    }
    return true;
}

// ==========================================================
// ONE TEST
// ==========================================================

uint8_t UsbTests::fillPayload(Message message) {
    uint8_t* p = payload_;
    switch (message) {
        case TEXT_100:  // ICD reference B
            for (uint8_t i = 0; i < 100; i++) p[i] = '0' + i % 10;
            return 100;
        case BAD_CHARACTER:
            p[0] = p[2] = 'A';
            p[1] = ' ';
            return 3;
        case OUTPUT_ON:
        case OUTPUT_OFF:
            p[0] = icd::CMD_SET_OUTPUT;
            p[1] = icd::OUTPUT_ID;
            p[2] = message == OUTPUT_ON ? icd::OUTPUT_ON : icd::OUTPUT_OFF;
            return 3;
        case GET_OUTPUT:
            p[0] = icd::CMD_GET_OUTPUT;
            p[1] = icd::OUTPUT_ID;
            return 2;
        case GET_STATUS:      p[0] = icd::CMD_GET_STATUS; return 1;
        case GET_COUNTERS:    p[0] = icd::CMD_GET_FAULT_COUNTERS; return 1;
        case UNKNOWN_COMMAND: p[0] = 0x09; return 1;
        default:              p[0] = icd::CMD_PING; return 1;
    }
}

void UsbTests::startTest(const Test& test) {
    test_ = test;
    running_ = true;
    testMs_ = nowMs_;
    uint8_t id = lastId_;
    if (test.id == NEW_ID) id = (uint8_t)(lastId_ + 1);  // FF + 1 = 00, the first ID
    if (test.id == OLD_ID) id = (uint8_t)(lastId_ - 1);
    if (test.fault) makeFault(test.fault);

    if (test.message == ASK_RESULT) return sendRequest(icd::ID_RESULT_REQ, id);
    if (test.message == ASK_STATUS) return sendRequest(icd::ID_STATUS_REQ, id);
    const bool isText = test.message == TEXT_100 || test.message == BAD_CHARACTER;
    const uint8_t length = fillPayload(test.message);
    sendMessage(isText ? icd::TYPE_TEST_DATA : icd::TYPE_TC, id, length, test.message == ONLY_START);
}

// Damage is made by the partner, before the frame reaches the program, as on a real bus. A lost frame is
// made by the fault hook of the program. Byte 2 and 3 of a DATA frame are the first codeword.
void UsbTests::makeFault(char fault) {
    switch (fault) {
        case 'b': return damageNext(icd::ID_TC_DATA, 3, 0x04);  // position 3: data bit 0 [ICD 3.5 "Data bits"]
        case 'd': return damageNext(icd::ID_TC_DATA, 3, 0x0C);
        case 'c': return damageNext(icd::ID_TC_START, icd::START_CRC + 1, 0x01);
        case 's': return damageNext(icd::ID_TC_DATA, 1, 0x01);
        case 'm': return damageNext(icd::ID_TC_DATA, 0, 0x40);
        default: faults_->armByDigit(fault);
    }
}

void UsbTests::finishTest(bool ok) {
    stop();
    finished_ = true;
    ok_ = ok;
}

void UsbTests::showResult() {
    finished_ = running_ = false;
    const bool right = ok_ && events_ == test_.events && lastNack_ == test_.nack;
    printResult(test_.name, right);
    if (!right) {
        Serial.print(F("      NACK "));
        Serial.print(lastNack_, HEX);
        Serial.print(F(", events "));
        Serial.print(events_, HEX);
        Serial.println(ok_ ? F("") : F(", no right answer"));
    }
    if (number_ == 0) return;
    if (right) passed_++;
    if (number_ < TEST_COUNT) {
        number_++;
        return startTest(testNumber(number_));
    }
    number_ = 0;
    printNumber(F("Longest loop in ms: "), (long)longestLoop_);
    printTotal(passed_, TEST_COUNT);
}

void UsbTests::poll(uint32_t nowMs) {
    if (freeze_ == FREEZE_NOW) hang(F("Hanging after 'started'."));
    checkTimeouts(nowMs);
    readLetter();
    // Longer than every wait of the ICD together in one test.
    if (running_ && !finished_ && nowMs - testMs_ > 8000) finishTest(false);
    if (finished_ && monitor_->quiet()) showResult();
}

// ==========================================================
// WHAT THE PARTNER SEES
// ==========================================================

void UsbTests::onFrame(char direction, const CanFrame& frame) {
    if (showFrames_) printFrame(direction, frame);
}

void UsbTests::onStored() {
    if (freeze_ == FREEZE_STORED) hang(F("Hanging after 'saved'."));
    if (freeze_ == FREEZE_STARTED) freeze_ = FREEZE_NOW;  // one loop later
}

void UsbTests::onTelemetry(uint8_t type) {
    if (type == icd::TYPE_TM) {
        const bool right = tmStart_[icd::START_MSG_ID] == icd::MSG_ID_HOUSEKEEPING &&
                           tmStart_[icd::START_LENGTH_LOW] == icd::HOUSEKEEPING_SIZE &&
                           tm_[0] == icd::NODE_NANO;
        // The repair of test 9. Bytes 15-18 of the record: [ICD 3.4 "FEC_CORRECTED_COUNT"]
        const bool repairShown = statusRepaired_ != 0 && (tm_[15] | tm_[16] | tm_[17] | tm_[18]) != 0;
        if (waitsForAnswer() && test_.message == ASK_STATUS) finishTest(right && statusSeen_ && repairShown);
        return;
    }
    if (!running_) {
        // Nobody asked: WP4 finished a saved command after a restart
        // [INT "Pending command recovered from Flash/EEPROM."]
        printResult(F("After the restart: saved command done, D4 is high"),
                    tm_[0] == icd::RESULT_SUCCESS && tm_[1] == icd::CMD_SET_OUTPUT &&
                    digitalRead(cfg::PIN_OUTPUT_0) == HIGH);
        return;
    }
    if (waitsForAnswer() && tmStart_[icd::START_MSG_ID] == msgId_) finishTest(resultIsRight());
}

// The answers of [ICD 3.4 "Result data"], byte by byte.
bool UsbTests::resultIsRight() const {
    const uint8_t length = tmStart_[icd::START_LENGTH_LOW];
    if (tm_[0] != icd::RESULT_SUCCESS) return false;
    switch (test_.message) {
        case PING:       return length == 2 && tm_[1] == icd::CMD_PING;
        case OUTPUT_ON:  return length == 4 && tm_[1] == icd::CMD_SET_OUTPUT && tm_[2] == icd::OUTPUT_ID &&
                                tm_[3] == icd::OUTPUT_ON && digitalRead(cfg::PIN_OUTPUT_0) == HIGH;
        case OUTPUT_OFF: return length == 4 && tm_[1] == icd::CMD_SET_OUTPUT && tm_[2] == icd::OUTPUT_ID &&
                                tm_[3] == icd::OUTPUT_OFF && digitalRead(cfg::PIN_OUTPUT_0) == LOW;
        case GET_OUTPUT: return length == 4 && tm_[1] == icd::CMD_GET_OUTPUT && tm_[2] == icd::OUTPUT_ID &&
                                tm_[3] == (digitalRead(cfg::PIN_OUTPUT_0) == HIGH ? 1 : 0);
        case GET_STATUS: return length == 8 && tm_[1] == icd::CMD_GET_STATUS && tm_[2] == icd::HEALTH_HEALTHY;
        // Bytes 14-17: codewords repaired by Hamming, at least the one of test 9
        case GET_COUNTERS: return length == icd::MAX_RESULT && tm_[1] == icd::CMD_GET_FAULT_COUNTERS &&
                                  (tm_[14] | tm_[15] | tm_[16] | tm_[17]) != 0;
        // [ICD 3.6 "`00 64` is the length 100 and `E331` is the CRC of the text alone."]
        case TEXT_100:
        case ASK_RESULT: return length == 6 && tm_[1] == icd::CMD_TEST_DATA && tm_[2] == 0 &&
                                tm_[3] == 100 && tm_[4] == 0xE3 && tm_[5] == 0x31;
        default: return false;
    }
}
#endif
