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

int main() {
    testMessage(); testStartAgain(); testWrongCrc(); testTimeout();
    return report("Module tc_receiver");
}
