// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
#include "wp3_config.h"
#if WP3_USB_TEST
#include "usb_partner.h"
#include <string.h>
#include "wp2/codec.h"

typedef UsbPartner P;

// ==========================================================
// THE TESTS
// ==========================================================

// [INT "Verification matrix"] gives the V-numbers. V-tests that need real CAN or both boards
// are not passed by this series: README.md says what is covered only partly.
static const uint8_t TEST_COUNT = 21;

static P::Test testNumber(uint8_t number) {
    switch (number) {
        // Commands: [INT "Normal short / 100-character command"]
        case 1:  return {F("PING"), P::PING, P::NEW_ID, 0, 0, 0, false};
        case 2:  return {F("SET_OUTPUT on, D4 is high"), P::OUTPUT_ON, P::NEW_ID, 0, 0, 0, false};
        case 3:  return {F("GET_OUTPUT says on"), P::GET_OUTPUT, P::NEW_ID, 0, 0, 0, false};
        case 4:  return {F("SET_OUTPUT off, D4 is low"), P::OUTPUT_OFF, P::NEW_ID, 0, 0, 0, false};
        case 5:  return {F("GET_STATUS"), P::GET_STATUS, P::NEW_ID, 0, 0, 0, false};
        case 6:  return {F("Text of 100 characters, CRC E331"), P::TEXT_100, P::NEW_ID, 0, 0, 0, false};
        // Repeats: [INT "Duplicate acknowledged without executing again; result recovered."]
        case 7:  return {F("Same message again: saved result"), P::TEXT_100, P::SAME_ID, 0, P::STORED_TWICE, 0, false};
        case 8:  return {F("RESULT_REQ: saved result"), P::ASK_RESULT, P::SAME_ID, 0, 0, 0, false};
        // Faults: [INT "Single-bit, double-bit, CRC errors"] and [INT "V-03/04"]
        case 9:  return {F("Fault 1, one wrong bit: repaired"), P::GET_OUTPUT, P::NEW_ID, '1', 0, 0, false};
        case 10: return {F("Fault 2, two wrong bits: NACK 02, retry"), P::GET_OUTPUT, P::NEW_ID, '2', P::SENT_AGAIN, icd::ERR_HAMMING, false};
        case 11: return {F("Fault 3, wrong CRC: NACK 01, retry"), P::GET_OUTPUT, P::NEW_ID, '3', P::SENT_AGAIN, icd::ERR_CRC, false};
        case 12: return {F("Fault 4, lost segment: retry"), P::GET_OUTPUT, P::NEW_ID, '4', P::SENT_AGAIN, 0, false};
        case 13: return {F("Fault 5, lost ACK: not added twice"), P::TEXT_100, P::NEW_ID, '5', P::SENT_AGAIN | P::DUPLICATE_ACK, 0, false};
        case 14: return {F("Fault 6, lost ACK_STORED: not done twice"), P::GET_OUTPUT, P::NEW_ID, '6', P::SENT_AGAIN | P::STORED_TWICE, 0, false};
        // Refusals: the codes of [ICD 3.5 "Error codes"]
        case 15: return {F("Half a message: NACK 09 after 2 s"), P::ONLY_START, P::NEW_ID, 0, 0, icd::ERR_MESSAGE_TIMEOUT, true};
        case 16: return {F("Unknown command: NACK 06"), P::UNKNOWN_COMMAND, P::NEW_ID, 0, 0, icd::ERR_COMMAND, true};
        case 17: return {F("Text with a space: NACK 0A"), P::BAD_CHARACTER, P::NEW_ID, 0, 0, icd::ERR_CHARACTER, true};
        case 18: return {F("Old ID: NACK 16"), P::PING, P::OLD_ID, 0, 0, icd::ERR_UNKNOWN_ID, true};
        case 19: return {F("Same ID, other command: NACK 13"), P::PING, P::SAME_ID, 0, 0, icd::ERR_ID_CONFLICT, true};
        // Telemetry: [INT "Status request / missing heartbeat"]
        case 20: return {F("GET_FAULT_COUNTERS: repair is counted"), P::GET_COUNTERS, P::NEW_ID, 0, 0, 0, false};
        default: return {F("STATUS_REQ: status and housekeeping"), P::ASK_STATUS, P::NEW_ID, 0, 0, 0, false};
    }
}

// ==========================================================
// THE MESSAGES
// ==========================================================

static bool isText(uint8_t message) { return message == P::TEXT_100 || message == P::BAD_CHARACTER; }

// The bytes are made one by one, so that no buffer of 100 bytes is needed.
static uint8_t lengthOf(uint8_t message) {
    switch (message) {
        case P::TEXT_100:      return 100;
        case P::OUTPUT_ON:
        case P::OUTPUT_OFF:
        case P::BAD_CHARACTER: return 3;
        case P::GET_OUTPUT:    return 2;
        default:               return 1;
    }
}

static uint8_t byteOf(uint8_t message, uint8_t i) {
    switch (message) {
        case P::TEXT_100:        return (uint8_t)('0' + i % 10);  // ICD reference B
        case P::BAD_CHARACTER:   return i == 1 ? ' ' : 'A';
        case P::OUTPUT_ON:       return i == 0 ? icd::CMD_SET_OUTPUT : (i == 1 ? icd::OUTPUT_ID : icd::OUTPUT_ON);
        case P::OUTPUT_OFF:      return i == 0 ? icd::CMD_SET_OUTPUT : icd::OUTPUT_ID;  // OFF is 00 too
        case P::GET_OUTPUT:      return i == 0 ? icd::CMD_GET_OUTPUT : icd::OUTPUT_ID;
        case P::GET_STATUS:      return icd::CMD_GET_STATUS;
        case P::GET_COUNTERS:    return icd::CMD_GET_FAULT_COUNTERS;
        case P::UNKNOWN_COMMAND: return 0x09;
        default:                 return icd::CMD_PING;
    }
}

// [ICD 3.5 "TYPE (1), MSG_ID (1), LENGTH (2, high byte first), original decoded payload"]
static uint16_t crcOfTest(uint8_t message, uint8_t msgId) {
    const uint8_t length = lengthOf(message);
    const uint8_t header[4] = {isText(message) ? icd::TYPE_TEST_DATA : icd::TYPE_TC, msgId, 0, length};
    uint16_t crc = codec::crc16(header, sizeof(header));
    for (uint8_t i = 0; i < length; i++) {
        const uint8_t byte = byteOf(message, i);
        crc = codec::crc16_update(crc, &byte, 1);
    }
    return crc;
}

// ==========================================================
// START-UP AND LETTERS
// ==========================================================

UsbPartner::UsbPartner()
    : faults_(0), nowMs_(0), testMs_(0), pieceMs_(0), longestLoop_(0), test_(), testNumber_(0),
      passed_(0), step_(IDLE), msgId_(0), seq_(0), attempts_(0), events_(0), lastNack_(0),
      statusSeen_(false), freeze_(NO_FREEZE), showFrames_(false), heartbeatSeen_(false), health_(0),
      lastId_(icd::MSG_ID_NONE), tmNext_(0), inboxCount_(0) {}

static void help() {
    Serial.println(F("USB test build 0.9. No CAN is used. Type one letter and press Enter:"));
    Serial.println(F("  a  run all tests, about 10 s"));
    Serial.println(F("  w  hang after 'saved'. The watchdog must restart the Uno"));
    Serial.println(F("  x  hang after 'started'. The same"));
    Serial.println(F("  v  show or hide every frame"));
}

bool UsbPartner::begin() {
    help();
    return true;
}

// Lets the board hang on purpose, so that only the watchdog can help.
static void hang() {
    Serial.println(F("Hanging now. Wait about 4 s."));
    Serial.flush();
    while (true) delay(10);
}

void UsbPartner::readLetter() {
    if (!Serial.available()) return;
    const char letter = (char)Serial.read();
    if (letter == '\n' || letter == '\r') return;
    if (letter == 'v') {
        showFrames_ = !showFrames_;
        Serial.println(showFrames_ ? F("Frames: shown") : F("Frames: hidden"));
        return;
    }
    if (letter != 'a' && letter != 'w' && letter != 'x') return help();
    if (step_ != IDLE || testNumber_ != 0) return;  // still busy
    if (!heartbeatSeen_) {
        Serial.println(F("No heartbeat yet. Wait 1 s and type the letter again."));
        return;
    }
    if (health_ == icd::HEALTH_ERROR) {
        Serial.println(F("Storage is not prepared. Upload storage_check, type p, come back."));
        return;
    }
    if (lastId_ != icd::MSG_ID_NONE && lastId_ > 0xE0) {
        Serial.println(F("IDs are almost used up. Upload storage_check, type p, come back."));
        return;
    }
    if (letter == 'a') {
        passed_ = 0;
        testNumber_ = 1;
        startTest(testNumber(1));
        return;
    }
    freeze_ = (letter == 'w') ? FREEZE_STORED : FREEZE_STARTED;
    startTest(testNumber(2));  // SET_OUTPUT on: D4 shows whether it was done after the restart
}

// ==========================================================
// ONE TEST
// ==========================================================

void UsbPartner::startTest(const Test& test) {
    test_ = test;
    events_ = lastNack_ = 0;
    statusSeen_ = false;
    attempts_ = 0;
    seq_ = icd::SEQ_START;
    testMs_ = nowMs_;
    if (test.id == NEW_ID) msgId_ = (uint8_t)(lastId_ + 1);  // FF + 1 = 00, the first ID
    if (test.id == SAME_ID) msgId_ = lastId_;
    if (test.id == OLD_ID) msgId_ = (uint8_t)(lastId_ - 1);
    if (test.fault) faults_->armByDigit(test.fault);

    if (test.message == ASK_RESULT) {
        const CanFrame frame = {icd::ID_RESULT_REQ, icd::RESULT_REQ_SIZE, {msgId_, 0, 0, 0, 0, 0, 0, 0}};
        give(frame);
        step_ = WAIT_ANSWER;
    } else if (test.message == ASK_STATUS) {
        const CanFrame frame = {icd::ID_STATUS_REQ, icd::STATUS_REQ_SIZE, {0, 0, 0, 0, 0, 0, 0, 0}};
        give(frame);
        step_ = WAIT_ANSWER;
    } else {
        sendPiece();
    }
}

void UsbPartner::finishTest(bool ok) {
    step_ = IDLE;
    const bool right = ok && events_ == test_.events && lastNack_ == test_.nack;
    Serial.print(right ? F("OK    ") : F("FAIL  "));
    if (testNumber_ != 0) {
        Serial.print(testNumber_, DEC);
        Serial.print(F(" "));
    }
    Serial.println(test_.name);
    if (!right) {
        Serial.print(F("      NACK "));
        Serial.print(lastNack_, HEX);
        Serial.print(F(", events "));
        Serial.print(events_, HEX);
        Serial.println(ok ? F("") : F(", no right answer"));
    }
    if (testNumber_ == 0) return;
    if (right) passed_++;
    if (testNumber_ < TEST_COUNT) {
        testNumber_++;
        startTest(testNumber(testNumber_));
        return;
    }
    testNumber_ = 0;
    Serial.print(F("Longest loop in ms: "));
    Serial.println(longestLoop_, DEC);
    Serial.print(F("Passed "));
    Serial.print(passed_, DEC);
    Serial.print(F(" of "));
    Serial.println(TEST_COUNT, DEC);
}

// [ICD 3.1 "Send one piece, wait for the answer, then send the next"]
void UsbPartner::sendPiece() {
    const uint8_t length = lengthOf(test_.message);
    if (seq_ == icd::SEQ_START) {
        give(makeStart(icd::ID_TC_START, isText(test_.message) ? icd::FLAGS_DATA : icd::FLAGS_COMMAND,
                       msgId_, length, crcOfTest(test_.message, msgId_)));
    } else {
        uint8_t bytes[icd::BYTES_PER_FRAME];
        const uint8_t count = bytesInSegment(length, seq_);
        for (uint8_t i = 0; i < count; i++) {
            bytes[i] = byteOf(test_.message, (uint8_t)(seq_ * icd::BYTES_PER_FRAME + i));
        }
        CanFrame frame = makeData(icd::ID_TC_DATA, msgId_, 0, bytes, count);
        frame.data[1] = seq_;
        give(frame);
    }
    attempts_++;
    pieceMs_ = nowMs_;
    step_ = WAIT_ACK;
}

void UsbPartner::sendAgain(bool wholeMessage) {
    events_ |= SENT_AGAIN;
    if (attempts_ >= icd::MAX_ATTEMPTS) return finishTest(false);
    if (wholeMessage) {
        seq_ = icd::SEQ_START;
        attempts_ = 0;
    }
    sendPiece();
}

void UsbPartner::poll(uint32_t nowMs) {
    nowMs_ = nowMs;
    if (freeze_ == FREEZE_NOW) hang();
    readLetter();
    if (step_ == IDLE) return;
    // [OWN] Longer than every wait of the ICD together in one test.
    if (nowMs - testMs_ > 8000) return finishTest(false);
    // [ICD 3.1 "ACK for one segment | 250 ms"]. ONLY_START stays silent on purpose.
    if (step_ == WAIT_ACK && nowMs - pieceMs_ >= icd::SEGMENT_ACK_MS &&
        !(test_.message == ONLY_START && seq_ != icd::SEQ_START)) {
        return sendAgain(false);
    }
    // [ICD 3.1 "ACK_STORED, or the final TM_ACK for a complete result | 2 s"]
    if (step_ == WAIT_STORED && nowMs - pieceMs_ >= icd::MESSAGE_ACK_MS) sendAgain(true);
}

// ==========================================================
// FRAMES
// ==========================================================

void UsbPartner::print(char direction, const CanFrame& frame) {
    if (!showFrames_) return;
    Serial.print(direction);
    Serial.print(F(" "));
    Serial.print(frame.id, HEX);
    for (uint8_t i = 0; i < frame.dlc; i++) {
        Serial.print(frame.data[i] < 0x10 ? F(" 0") : F(" "));
        Serial.print(frame.data[i], HEX);
    }
    Serial.println();
}

// To the program under test
void UsbPartner::give(const CanFrame& frame) {
    print('>', frame);
    if (inboxCount_ < sizeof(inbox_) / sizeof(inbox_[0])) inbox_[inboxCount_++] = frame;
}

bool UsbPartner::receive(CanFrame& frame) {
    if (inboxCount_ == 0) return false;
    frame = inbox_[0];
    inboxCount_--;
    memmove(inbox_, inbox_ + 1, inboxCount_ * sizeof(CanFrame));
    return true;
}

// From the program under test
bool UsbPartner::send(const CanFrame& frame) {
    // A real STM32 has time for each answer. Here the program waits when the inbox is full.
    if (inboxCount_ > 1) return false;
    print('<', frame);
    switch (frame.id) {
        case icd::ID_ACK:
            onAck(frame);
            break;
        case icd::ID_NACK:
            onNack(frame);
            break;
        case icd::ID_ACK_STORED:
            if (freeze_ == FREEZE_STORED) hang();
            if (freeze_ == FREEZE_STARTED) freeze_ = FREEZE_NOW;  // one loop later
            if (step_ != WAIT_STORED || frame.data[0] != msgId_) break;
            if (frame.data[2] == icd::REPLY_DUPLICATE) events_ |= STORED_TWICE;
            lastId_ = msgId_;
            step_ = WAIT_ANSWER;
            break;
        case icd::ID_HEARTBEAT_NANO:
            heartbeatSeen_ = true;
            health_ = frame.data[0];
            if (step_ == IDLE) lastId_ = frame.data[1];
            {   // the STM32 has a heartbeat too [ICD 3.1 "a heartbeat every 1 s"]
                const CanFrame answer = {icd::ID_HEARTBEAT_NUCLEO, icd::HEARTBEAT_SIZE, {0, 0xFF, 0, 0, 0, 0, 0, 0}};
                give(answer);
            }
            break;
        case icd::ID_TM_STATUS:
            statusSeen_ = true;
            break;
        case icd::ID_TM_START:
            onTelemetryStart(frame);
            break;
        case icd::ID_TM_DATA:
            onTelemetryData(frame);
            break;
        default:  // TC_RESULT: the DONE message that follows has the same code and more
            break;
    }
    return true;
}

void UsbPartner::onAck(const CanFrame& frame) {
    if (step_ != WAIT_ACK || frame.data[0] != msgId_ || frame.data[1] != seq_) return;
    if (frame.data[2] == icd::REPLY_DUPLICATE) events_ |= DUPLICATE_ACK;
    const bool last = seq_ != icd::SEQ_START && seq_ + 1 == frameCount(lengthOf(test_.message));
    if (last) {
        step_ = WAIT_STORED;
        pieceMs_ = nowMs_;
        return;
    }
    seq_ = (seq_ == icd::SEQ_START) ? 0 : (uint8_t)(seq_ + 1);
    attempts_ = 0;
    if (test_.message == ONLY_START) return;
    sendPiece();
}

void UsbPartner::onNack(const CanFrame& frame) {
    if (step_ == IDLE || frame.data[0] != msgId_) return;
    lastNack_ = frame.data[2];
    if (test_.refused) return finishTest(true);
    // [ICD 3.1 "Retry the segment that the NACK indicates. If its SEQ is FE or FF, restart the
    // message from START."]
    sendAgain(frame.data[1] >= icd::SEQ_MESSAGE);
}

// ==========================================================
// RESULTS AND HOUSEKEEPING
// ==========================================================

void UsbPartner::onTelemetryStart(const CanFrame& frame) {
    if (frame.data[icd::START_LENGTH_LOW] > sizeof(tm_)) return;
    memcpy(tmStart_, frame.data, sizeof(tmStart_));
    tmNext_ = 0;
    give(makeReply(icd::ID_TM_ACK, frame.data[icd::START_MSG_ID], icd::SEQ_START, icd::REPLY_NEW));
}

void UsbPartner::onTelemetryData(const CanFrame& frame) {
    if (frame.data[0] != tmStart_[icd::START_MSG_ID] || frame.data[1] != tmNext_) return;
    const uint8_t place = (uint8_t)(tmNext_ * icd::BYTES_PER_FRAME);
    if (place + icd::BYTES_PER_FRAME > (uint8_t)sizeof(tm_)) return;
    uint16_t corrected = 0;
    if (!readData(frame, &tm_[place], corrected) || corrected != 0) return;
    give(makeReply(icd::ID_TM_ACK, frame.data[0], tmNext_, icd::REPLY_NEW));
    tmNext_++;
    if (tmNext_ < tmStart_[icd::START_TOTAL_FRAMES]) return;

    // [ICD 3.3 "TM_START | 03 | 04 DONE"] and [ICD 3.3 "TM_START | 01 | 05 TM"]
    const uint8_t type = tmStart_[icd::START_FLAGS] == icd::FLAGS_COMMAND ? icd::TYPE_DONE : icd::TYPE_TM;
    const uint16_t crc = ((uint16_t)tmStart_[icd::START_CRC] << 8) | tmStart_[icd::START_CRC + 1];
    if (messageCrc(type, frame.data[0], tm_, tmStart_[icd::START_LENGTH_LOW]) != crc) return;
    give(makeReply(icd::ID_TM_ACK, frame.data[0], icd::SEQ_MESSAGE, icd::REPLY_NEW));
    onTelemetryComplete(type);
}

void UsbPartner::onTelemetryComplete(uint8_t type) {
    if (type == icd::TYPE_TM) {
        const bool right = tmStart_[icd::START_MSG_ID] == icd::MSG_ID_HOUSEKEEPING &&
                           tmStart_[icd::START_LENGTH_LOW] == icd::HOUSEKEEPING_SIZE &&
                           tm_[0] == icd::NODE_NANO;
        if (step_ == WAIT_ANSWER && test_.message == ASK_STATUS) finishTest(right && statusSeen_);
        return;
    }
    if (step_ == IDLE) {
        // Nobody asked: WP4 finished a saved command after a restart
        // [INT "Pending command recovered from Flash/EEPROM."]
        const bool right = tm_[0] == icd::RESULT_SUCCESS && tm_[1] == icd::CMD_SET_OUTPUT &&
                           digitalRead(cfg::PIN_OUTPUT_0) == HIGH;
        Serial.println(right ? F("OK    After the restart: saved command done, D4 is high")
                             : F("FAIL  After the restart: other result than SET_OUTPUT on"));
        return;
    }
    if (step_ == WAIT_ANSWER && tmStart_[icd::START_MSG_ID] == msgId_) finishTest(resultIsRight());
}

// The answers of [ICD 3.4 "Result data"], byte by byte.
bool UsbPartner::resultIsRight() const {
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
