// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// tc_receiver with only the modules below it. The list of refused frames is in test_logic.cpp.
#include "../check.h"
#include "../frames.h"
#include "../../../src/wp3_abhi/program/tc_receiver.h"

struct Receiver {
    Counters wp4{}; Diagnostics diagnostics{wp4}; TcReceiver rx{diagnostics};
    std::vector<CanFrame> replies; bool complete = false;
    void keep(const Replies& r) { replies.assign(r.frame, r.frame + r.count); }
    void give(const CanFrame& f, uint32_t t) { Replies r; r.count = 0; complete = rx.onFrame(f, t, r); keep(r); }
    void wait(uint32_t t) { Replies r; r.count = 0; rx.checkTimeout(t, r); keep(r); }
    bool answered(uint16_t id, Bytes b) const { return replies.size() == 1 && same(replies[0], id, b); }
};
static const Bytes TEXT = {'A', '1', 'b', 'Z'};
static const CanFrame START_B = frameOf(0x100, {1, 2, 1, 0, 4, 2, 0x63, 0x89});
static CanFrame segment(uint8_t seq) { return makeData(0x101, 2, seq, TEXT.data(), 4); }

static void testMessage() {
    Receiver r;
    CHECK(!r.rx.receiving());
    r.give(START_B, 0);    CHECK(r.answered(0x110, {2, 0xFF, 0}) && !r.complete && r.rx.receiving());
    r.give(segment(0), 1); CHECK(r.answered(0x110, {2, 0, 0}) && !r.complete);
    r.give(segment(1), 2); CHECK(r.answered(0x110, {2, 1, 0}) && r.complete && !r.rx.receiving());
    CHECK(r.rx.type() == 7 && r.rx.msgId() == 2 && r.rx.length() == 4 && r.rx.lastSeq() == 1);
    CHECK(memcmp(r.rx.payload(), TEXT.data(), 4) == 0);
    r.give(segment(1), 3); CHECK(r.answered(0x110, {2, 1, 1}) && !r.complete);  // repeated: not offered again
    CHECK(r.diagnostics.acceptedSegments == 2 && r.diagnostics.lastError == 0);
    r.give(frameOf(0x120, {2, 0, 0}), 4); CHECK(r.replies.empty() && !r.complete);  // not a command frame
}

static void testStartAgain() {
    Receiver r;
    r.give(START_B, 0); r.give(segment(0), 1);
    r.give(START_B, 2);    CHECK(r.answered(0x110, {2, 0xFF, 0}));  // the same START after data: from the beginning
    r.give(segment(1), 3); CHECK(r.answered(0x111, {2, 0, 3}));
    r.give(segment(0), 4); r.give(segment(1), 5); CHECK(r.complete);
}

// The last segment is accepted, but the message is not.
static void testWrongCrc() {
    Receiver r; CanFrame start = START_B; start.data[7] ^= 1;
    r.give(start, 0); r.give(segment(0), 1); r.give(segment(1), 2);
    CHECK(!r.complete && !r.rx.receiving() && r.replies.size() == 2);
    CHECK(has(r.replies, 0x110, {2, 1, 0}) && has(r.replies, 0x111, {2, 0xFE, 1}));
    CHECK(r.diagnostics.crcErrors == 1);
}

static void testTimeout() {
    Receiver r;
    r.wait(9000); CHECK(r.replies.empty());  // no message, no timeout
    r.give(START_B, 10000); r.give(segment(0), 11000);
    r.give(segment(0), 12500);               // repeated data is not new data
    r.wait(12999); CHECK(r.replies.empty() && r.rx.receiving());
    r.wait(13000); CHECK(r.answered(0x111, {2, 0xFE, 9}) && !r.rx.receiving());
    r.wait(20000); CHECK(r.replies.empty());  // reported once
}

// ==========================================================
// DAMAGE ON THE WAY FROM THE STM32
// ==========================================================

// Sends message B as the STM32 does [ICD 3.1 "Send one piece, wait for the answer, then send the next"],
// with the rules of [ICD 3.1 "Which errors may we retry?"]. The first time, piece `damaged` arrives with
// two bytes changed.
struct Stm32 {
    enum Reaction { REPAIRED, SENT_AGAIN, NO_ANSWER, NOT_NOTICED, NO_RETRY_IN_ICD, REACTIONS };
    Receiver r; uint32_t t = 0; int sent = 0;
    Reaction reaction = NOT_NOTICED;  // to the damaged frame
    bool wrongMessage = false;

    bool deliver(int damaged, int at, uint16_t wrongBits) {
        int piece = 0, attempts = 0;  // piece 0 = START, then segment 0 and 1
        bool damage = true;
        while (t < 20000 && sent < 20) {
            CanFrame f = piece == 0 ? START_B : segment((uint8_t)(piece - 1));
            const bool now = damage && piece == damaged;
            if (now) { f.data[at] ^= (uint8_t)(wrongBits >> 8); f.data[at + 1] ^= (uint8_t)wrongBits; damage = false; }
            const uint32_t repaired = r.wp4.fecCorrected;
            r.wait(t); r.give(f, t); sent++; attempts++;
            const uint8_t seq = piece == 0 ? 0xFF : (uint8_t)(piece - 1);
            const CanFrame* answer = r.replies.empty() ? nullptr : &r.replies.back();
            const uint8_t code = answer && answer->id == 0x111 ? answer->data[2] : 0;
            const bool mayRetry = code == 1 || code == 2 || code == 3 || code == 7 || code == 9;
            if (now) {
                reaction = !answer ? NO_ANSWER : code && mayRetry ? SENT_AGAIN : code ? NO_RETRY_IN_ICD
                         : r.wp4.fecCorrected > repaired ? REPAIRED : NOT_NOTICED;
            }
            if (r.complete) {
                const bool right = r.rx.type() == 7 && r.rx.msgId() == 2 && r.rx.length() == 4 &&
                                   !memcmp(r.rx.payload(), TEXT.data(), 4);
                wrongMessage = wrongMessage || !right;
                return right;
            }
            if (answer && answer->data[0] == 2 && code) {
                if (code == 7) t += 2000;  // busy: [ICD 3.1 "Yes, after waiting"]
                const int asked = answer->data[1] >= 0xFE ? 0 : answer->data[1] + 1;
                if (asked != piece) attempts = 0;
                piece = asked;
            } else if (answer && answer->data[0] == 2 && answer->data[1] == seq) {
                piece++; attempts = 0;
            } else {
                t += 250;  // no answer for this piece
            }
            if (attempts == 4) piece = attempts = 0;  // [ICD 3.1 "4 in total"], then the complete message
            t++;
        }
        return false;
    }
};

// Every single wrong bit in every byte of the three frames. The message always arrives in the end, and
// a wrong one is never accepted. Damage that is not noticed in the START frame is found later, by the ID,
// the size or the CRC. This STM32 also tries again after code 04, 05 and 0F [P-34].
static void testEveryWrongBit() {
    int reactions[3][Stm32::REACTIONS] = {}, lost = 0, wrong = 0, most = 0;
    const int size[3] = {8, 8, 4};
    for (int piece = 0; piece < 3; piece++) {
        for (int bit = 0; bit < 8 * size[piece]; bit++) {
            Stm32 s;
            const int at = bit / 16 * 2;
            if (!s.deliver(piece, at, (uint16_t)(1 << bit % 16))) lost++;
            wrong += s.wrongMessage;
            reactions[piece][s.reaction]++;
            if (s.sent > most) most = s.sent;
        }
    }
    CHECK(lost == 0 && wrong == 0);
    CHECK(most == 10);  // instead of 3 without damage
    const int expected[3][Stm32::REACTIONS] = {
        // Repaired, asked again, no answer, not noticed yet, a code that the ICD has no retry rule for [P-34]
        {0, 0, 0, 27, 37},    // START. Not noticed: MSG_ID, CRC, and the changes that look valid
        {39, 17, 8, 0, 0},    // segment 0. No answer: wrong MSG_ID
        {13, 10, 8, 0, 1}};   // segment 1
    CHECK(memcmp(reactions, expected, sizeof(expected)) == 0);
}

// Every two wrong bits in one codeword: that segment is asked for again.
static void testEveryTwoWrongBits() {
    int notAsked = 0, lost = 0;
    for (int word = 0; word < 4; word++) {
        for (int a = 0; a < 16; a++) for (int b = a + 1; b < 16; b++) {
            Stm32 s;
            if (!s.deliver(word < 3 ? 1 : 2, word < 3 ? 2 + 2 * word : 2, (uint16_t)(1 << a | 1 << b))) lost++;
            if (s.reaction != Stm32::SENT_AGAIN || s.sent != 4 || s.wrongMessage) notAsked++;
        }
    }
    CHECK(lost == 0 && notAsked == 0);
}

int main() {
    testMessage(); testStartAgain(); testWrongCrc(); testTimeout(); testEveryWrongBit(); testEveryTwoWrongBits();
    return report("Module tc_receiver");
}
