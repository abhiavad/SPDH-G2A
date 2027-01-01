// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Computer tests for WP3. Expected bytes are copied from ICD v1.0, sections 3.3 to 3.6.
// Lucho's storage is replaced by a stand-in here: test_storage.cpp uses his real code.
#include "check.h"
#include "program_bench.h"

struct LogicBench : private FakeStore, Bench {
    FakeStore& store;
    LogicBench() : Bench(static_cast<FakeStore&>(*this)), store(*this) {}
    void boot() { node.begin(t); }
    // Everything sent since the last call, without heartbeats.
    std::vector<CanFrame> sent() {
        std::vector<CanFrame> v;
        for (auto& f : log) if (f.id != 0x301) v.push_back(f);
        log.clear();
        return v;
    }
};

static const CanFrame START_A = frameOf(0x100, {1, 1, 3, 0, 3, 1, 0xDE, 0xA2});
static const CanFrame DATA_A = frameOf(0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 0x07});

static void testReferenceA() {
    LogicBench b; b.boot(); b.run(2);
    b.give(START_A); b.give(DATA_A, 40);
    auto s = b.sent();
    std::vector<std::pair<uint16_t, Bytes>> want = {
        {0x110, {1, 0xFF, 0}}, {0x110, {1, 0, 0}}, {0x113, {1, 0, 0}}, {0x112, {1, 0, 0}},
        {0x212, {1, 1, 3, 0, 4, 2, 0x46, 0x45}}, {0x213, {1, 0, 0, 0, 0, 0x1E, 0, 0}}, {0x213, {1, 1, 0x10, 0x07}}};
    CHECK(s.size() == want.size());
    for (size_t i = 0; i < want.size() && i < s.size(); i++) CHECK(same(s[i], want[i].first, want[i].second));
    CHECK(b.out.state == 1);
    b.give(frameOf(0x103, {1}), 40);  // RESULT_REQ: result again, no second execution
    s = b.sent();
    CHECK(s.size() == 4 && s[0].id == 0x112 && s[1].id == 0x212);
    CHECK(b.out.calls == 2);  // start-up and one execution

    // The same, with every TM_ACK written out. After the last one nothing is sent again.
    LogicBench c; c.answerTm = false; c.boot(); c.run(2);
    c.give(START_A); c.give(DATA_A, 40);
    for (const CanFrame& ack : {frameOf(0x120, {1, 0xFF, 0}), frameOf(0x120, {1, 0, 0}),
                                frameOf(0x120, {1, 1, 0}), frameOf(0x120, {1, 0xFE, 0})}) c.give(ack);
    s = c.sent();
    CHECK(s.size() == want.size());
    for (size_t i = 0; i < want.size() && i < s.size(); i++) CHECK(same(s[i], want[i].first, want[i].second));
    c.run(2500);
    CHECK(count(c.sent(), 0x212) == 0);
}

static void testReferenceB() {
    LogicBench b; b.boot(); b.run(2);
    b.give(frameOf(0x100, {1, 2, 1, 0, 4, 2, 0x63, 0x89}));
    b.give(frameOf(0x101, {2, 0, 0x14, 0x84, 0x13, 0x04, 0x06, 0x18}));
    b.give(frameOf(0x101, {2, 1, 0x05, 0x50}), 40);
    CHECK((b.store.result == Bytes{0, 0, 0, 4, 0xF8, 0x8A}));
    b.sent();
    Bytes text; for (int i = 0; i < 100; i++) text.push_back((uint8_t)('0' + i % 10));
    b.message(7, 3, text); b.run(40);
    CHECK(count(b.sent(), 0x110) == 35);
    CHECK((b.store.result == Bytes{0, 0, 0, 0x64, 0xE3, 0x31}));
}

static void testReferenceC() {
    LogicBench b; b.store.wp4.resets = 1; b.boot();
    b.can.rx.push_back(frameOf(0x300, {0, 0xFF, 0, 0}));
    for (int i = 0; i < 5; i++) { b.run(1000); b.can.rx.push_back(frameOf(0x300, {0, 0xFF, 0, 0})); }
    b.run(60);
    auto s = b.sent();
    CHECK(s.size() == 10);
    if (s.size() == 10) {
        CHECK(same(s[0], 0x212, {1, 0xFF, 1, 0, 0x1B, 9, 0xE4, 0xF0}));
        CHECK(same(s[1], 0x213, {0xFF, 0, 0x10, 0x19, 0, 0, 0, 0}));
        CHECK(same(s[2], 0x213, {0xFF, 1, 0, 0, 0, 0, 0, 0}));
        CHECK(same(s[3], 0x213, {0xFF, 2, 0x10, 0x07, 0, 0, 0, 0}));
        for (uint8_t q = 3; q < 9; q++) CHECK(same(s[q + 1], 0x213, {0xFF, q, 0, 0, 0, 0, 0, 0}));
    }
}

static void testReceptionErrors() {
    LogicBench b; b.boot(); b.run(2);
    b.give(START_A); b.give(START_A);
    auto s = b.sent();
    CHECK(s.size() == 2 && same(s[1], 0x110, {1, 0xFF, 1}));  // repeated START
    b.give(frameOf(0x101, {2, 0, 0, 0x1E, 0, 0, 0x10, 7}));
    CHECK(b.sent().empty());                                  // wrong MSG_ID: ignored
    b.give(frameOf(0x101, {1, 0, 0, 0x1E}));
    CHECK(has(b.sent(), 0x111, {1, 0, 4}));                   // wrong frame length
    b.give(DATA_A, 40); b.sent();
    b.give(DATA_A);
    CHECK(has(b.sent(), 0x110, {1, 0, 1}));                   // last ACK lost: segment repeated
    CHECK(b.store.offers == 1);

    b.give(frameOf(0x101, {9, 0, 0x10, 7}));
    CHECK(has(b.sent(), 0x111, {9, 0xFF, 3}));                // data without START

    b.give(frameOf(0x100, {2, 5, 3, 0, 3, 1, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 5}));
    b.give(frameOf(0x100, {1, 5, 7, 0, 3, 1, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 0x0F}));
    b.give(frameOf(0x100, {1, 5, 3, 0, 3, 2, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 4}));
    b.give(frameOf(0x100, {1, 5, 3, 0, 0, 0, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 4}));
    b.give(frameOf(0x100, {1, 5, 1, 0, 101, 34, 0, 0})); CHECK(has(b.sent(), 0x111, {5, 0xFF, 4}));
    b.give(frameOf(0x100, {1, 0xFF, 3, 0, 1, 1, 0, 0})); CHECK(b.sent().empty());

    // Sequence rules inside a longer message, then the 2 s timeout.
    Bytes p; for (int i = 0; i < 9; i++) p.push_back((uint8_t)('a' + i));
    b.give(makeStart(0x100, 1, 6, 9, messageCrc(7, 6, p.data(), 9)));
    b.give(makeData(0x101, 6, 0, p.data(), 9)); b.sent();
    b.give(makeData(0x101, 6, 2, p.data(), 9)); CHECK(has(b.sent(), 0x111, {6, 1, 3}));  // segment missing
    b.give(makeData(0x101, 6, 0, p.data(), 9)); CHECK(has(b.sent(), 0x110, {6, 0, 1}));  // identical
    Bytes q = p; q[0] = 'x';
    b.give(makeData(0x101, 6, 0, q.data(), 9)); CHECK(has(b.sent(), 0x111, {6, 1, 3}));  // different
    b.give(frameOf(0x100, {1, 7, 3, 0, 1, 1, 0, 0})); CHECK(has(b.sent(), 0x111, {7, 0xFF, 7}));
    b.run(2000);
    CHECK(has(b.sent(), 0x111, {6, 0xFE, 9}));
    b.message(7, 6, p); b.run(40);
    CHECK(has(b.sent(), 0x113, {6, 2, 0}));                   // works again afterwards

    b.message(1, 8, {6}); b.run(10);
    CHECK(has(b.sent(), 0x111, {8, 0xFE, 6}));                // invalid command: never saved
    CHECK(b.store.offers == 2);
}

static void testStoreAnswers() {
    LogicBench b; b.boot(); b.run(2);
    b.give(START_A); b.give(DATA_A, 40); b.sent();
    b.store.next = {true, 1};
    b.give(START_A); b.give(DATA_A, 40);
    auto s = b.sent();
    CHECK(has(s, 0x113, {1, 0, 1})); CHECK(count(s, 0x112) == 1 && count(s, 0x212) == 1);
    CHECK(b.out.calls == 2);                                  // not executed again
    b.store.next = {false, 0x16};
    b.give(START_A); b.give(DATA_A, 40);
    s = b.sent();
    CHECK(has(s, 0x111, {1, 0xFE, 0x16})); CHECK(count(s, 0x113) == 0);
    b.give(frameOf(0x103, {9})); CHECK(has(b.sent(), 0x111, {9, 0xFE, 0x16}));  // unknown ID

    LogicBench c; c.boot(); c.run(2); c.store.saveWorks = false;  // result not saved: not announced
    c.give(START_A); c.give(DATA_A, 40);
    CHECK(count(c.sent(), 0x112) == 0);
    c.give(frameOf(0x103, {1})); CHECK(has(c.sent(), 0x111, {1, 0xFE, 7}));     // busy
    c.give(frameOf(0x102, {})); s = c.sent(); CHECK(!s.empty() && s[0].data[2] == 7);  // P-33: 0D before
}

static void testRecoveryAfterReset() {
    LogicBench b; const uint8_t on[3] = {3, 0, 1};
    b.store.offer(1, 4, on, 3); b.store.wp4.resets = 1;
    b.boot(); b.run(40);
    auto s = b.sent();
    CHECK(b.out.state == 1); CHECK(count(s, 0x112) == 1 && has(s, 0x112, {4, 0, 0}));

    LogicBench c; c.store.offer(1, 4, on, 3); c.store.fault = true;  // damaged record
    c.boot(); c.run(40);
    CHECK(c.out.state == 0); CHECK(count(c.sent(), 0x112) == 0);
    c.give(frameOf(0x102, {})); s = c.sent();
    CHECK(!s.empty() && s[0].id == 0x210 && s[0].data[0] == 2 && s[0].data[2] == 0x0D);
}

static void testCommands() {
    LogicBench b; b.boot(); b.run(500);
    b.message(1, 1, {1}); b.run(40); CHECK((b.store.result == Bytes{0, 1}));
    b.message(1, 2, {4, 0}); b.run(40); CHECK((b.store.result == Bytes{0, 4, 0, 0}));
    b.message(1, 3, {5}); b.run(60); CHECK(b.store.result.size() == 22 && b.store.result[1] == 5);
    b.out.works = false;
    b.message(1, 4, {3, 0, 1}); b.run(40); CHECK((b.store.result == Bytes{2, 3, 8}));

    // ICD example: healthy, ready, 120 s, no pending records.
    LogicBench c; c.boot();
    for (int i = 0; i < 120; i++) { c.can.rx.push_back(frameOf(0x300, {0, 0, 0, 0})); c.run(1000); }
    c.run(100);  // let housekeeping finish
    c.message(1, 1, {2}); c.run(40);
    CHECK((c.store.result == Bytes{0, 2, 0, 1, 0, 120, 0, 0}));
}

static void testHeartbeat() {
    LogicBench b; b.boot(); b.run(3500);
    int n = count(b.log, 0x301);
    CHECK(n == 3);
    CHECK(has(b.log, 0x301, {0, 0xFF, 0, 1}));
    b.log.clear(); b.run(1000);
    CHECK(has(b.log, 0x301, {1, 0xFF, 0, 4}));  // STM32 silent for 3 s: placeholder rule P-06
}

static void testSenderRetries() {
    LogicBench b; b.answerTm = false; b.boot(); b.run(2);
    b.give(START_A); b.give(DATA_A, 1500);
    auto s = b.sent();
    CHECK(count(s, 0x212) == 4);                 // 4 attempts, then stop
    b.give(frameOf(0x103, {1}), 10); b.sent();         // result can still be requested
    b.give(frameOf(0x120, {1, 0xFF, 0})); b.give(frameOf(0x120, {1, 0, 0}));
    b.give(frameOf(0x121, {1, 1, 2}));                 // NACK for segment 1: repeat it
    CHECK(count(b.sent(), 0x213) == 3);
    b.give(frameOf(0x120, {1, 1, 0})); b.run(1990);
    CHECK(count(b.sent(), 0x212) == 0);
    b.run(30);                                   // no final TM_ACK in 2 s: whole message again
    CHECK(count(b.sent(), 0x212) == 1);
    b.give(frameOf(0x121, {1, 0xFE, 0x13}), 600);      // ID conflict: do not retry
    CHECK(count(b.sent(), 0x212) == 0);
}

// The STM32 sends frames that are already damaged. [ICD 3.6 "Here we damage the data on purpose and check
// that the receiver reacts correctly."]
static void testDamagedFrames() {
    LogicBench b; b.boot(); b.run(2);
    const CanFrame startText = frameOf(0x100, {1, 2, 1, 0, 4, 2, 0x63, 0x89});
    const CanFrame data0 = frameOf(0x101, {2, 0, 0x14, 0x84, 0x13, 0x04, 0x06, 0x18});
    const CanFrame data1 = frameOf(0x101, {2, 1, 0x05, 0x50});
    b.give(startText); b.give(frameOf(0x101, {2, 0, 0x14, 0x85, 0x13, 0x04, 0x06, 0x18}));  // 1484 -> 1485
    b.give(data1, 40);
    CHECK((b.store.result == Bytes{0, 0, 0, 4, 0xF8, 0x8A}));
    // The STM32 is told in two ways: byte 5 of TM_STATUS, and byte 18 of the housekeeping, which comes by
    // itself every 5 s. [ICD 3.4 "15-18 | 4 | FEC_CORRECTED_COUNT"]
    b.sent(); b.give(frameOf(0x102, {}), 1);
    auto s = b.sent(); CHECK(!s.empty() && s[0].id == 0x210 && s[0].data[5] == 1);
    b.run(100); b.sent();
    b.run(5000); s = b.sent();
    CHECK(has(s, 0x213, {0xFF, 6, 0x10, 0x07, 0, 0, 0, 0}));

    b.give(startText); b.give(frameOf(0x101, {2, 0, 0x14, 0x87, 0x13, 0x04, 0x06, 0x18}));  // 1484 -> 1487
    CHECK(has(b.sent(), 0x111, {2, 0, 2}));
    b.give(data0); CHECK(has(b.sent(), 0x110, {2, 0, 0}));    // retry succeeds
    b.give(data1, 40); b.sent();

    const int offers = b.store.offers;
    b.give(frameOf(0x100, {1, 1, 3, 0, 3, 1, 0xDE, 0xA3}));   // DEA2 -> DEA3
    b.give(DATA_A, 40);
    CHECK(has(b.sent(), 0x111, {1, 0xFE, 1})); CHECK(b.store.offers == offers);
}

// What the person at the Serial Monitor is told.
static void testProblemReports() {
    LogicBench b; b.boot(); b.run(2);
    auto& p = b.problems.reports;
    b.give(START_A); b.give(DATA_A, 40);
    CHECK(p.empty());                                          // good frames: nothing
    const CanFrame start = frameOf(0x100, {1, 2, 1, 0, 4, 2, 0x63, 0x89});
    b.give(start); b.give(frameOf(0x101, {2, 0, 0x14, 0x85, 0x13, 0x04, 0x06, 0x18}));
    CHECK(p.size() == 1 && p[0].outcome == ProblemReport::REPAIRED && p[0].received.data[3] == 0x85);
    b.give(frameOf(0x101, {2, 1, 0x05, 0x53}));
    CHECK(p.size() == 2 && p[1].outcome == ProblemReport::REFUSED && p[1].nack[0] == 2 && p[1].nack[1] == 1 && p[1].nack[2] == 2);
    b.give(frameOf(0x101, {3, 1, 0x05, 0x50}));
    CHECK(p.size() == 3 && p[2].outcome == ProblemReport::IGNORED);  // another message ID
    b.run(2100);
    CHECK(p.size() == 4 && p[3].received.id == 0 && p[3].nack[1] == 0xFE && p[3].nack[2] == 9);
    b.sent(); b.give(frameOf(0x102, {1})); b.give(frameOf(0x103, {1, 1})); b.give(frameOf(0x300, {0}));
    CHECK(p.size() == 7 && p[6].outcome == ProblemReport::IGNORED && count(b.sent(), 0x210) == 0);  // wrong sizes
}

// Frames that do not arrive: only the fault hook can make that here.
static void testLostFrames() {
    LogicBench b; b.boot(); b.run(2);
    b.node.faults().arm(FAULT_LOSE_ACK_STORED, 0, 0, 0, 1);
    b.give(START_A); b.give(DATA_A, 40); CHECK(count(b.sent(), 0x113) == 0);
    int calls = b.out.calls; b.store.next = {true, 1};
    b.give(START_A); b.give(DATA_A, 40);
    CHECK(has(b.sent(), 0x113, {1, 0, 1})); CHECK(b.out.calls == calls);

    b.node.faults().arm(FAULT_LOSE_SEGMENT, 0, 0, 0, 1);
    b.give(START_A); b.sent(); b.give(DATA_A); CHECK(b.sent().empty());
    b.give(DATA_A); CHECK(has(b.sent(), 0x110, {1, 0, 0}));
    b.run(40); b.sent();
    b.node.faults().arm(FAULT_LOSE_ACK, 0, 0, 0, 1);
    b.give(START_A); b.give(DATA_A, 40); CHECK(!has(b.sent(), 0x110, {1, 0, 0}));
    b.give(DATA_A); CHECK(has(b.sent(), 0x110, {1, 0, 1}));
}

static void testBlockedBus() {
    LogicBench b; const uint8_t on[3] = {3, 0, 1};
    b.store.offer(1, 4, on, 3); b.can.blocked = true;
    b.boot(); b.run(3000);
    CHECK(b.out.state == 1);             // a saved command runs without a working bus
    b.can.blocked = false; b.run(1100); b.log.clear();
    b.give(frameOf(0x103, {4}), 40);
    CHECK(has(b.sent(), 0x112, {4, 0, 0}));
}

int main() {
    testReferenceA(); testReferenceB(); testReferenceC();
    testReceptionErrors(); testStoreAnswers(); testRecoveryAfterReset(); testCommands();
    testHeartbeat(); testSenderRetries(); testDamagedFrames(); testLostFrames(); testProblemReports(); testBlockedBus();
    return report("Program tests");
}
