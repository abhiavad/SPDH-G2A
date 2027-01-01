// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Computer tests for WP3. Expected bytes are copied from ICD v1.0, sections 3.3 to 3.6.
// Run with: tests/run_tests.sh
#include <stdio.h>
#include <string.h>
#include <deque>
#include <string>
#include <vector>
#include "../src/command_check.h"
#include "../src/uno_node.h"
#include "../src/wp2/codec.h"
#include "simon_reference.h"  // made by check_with_simon.py

static int checks = 0, failures = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using codec::HammingStatus;
typedef std::vector<uint8_t> Bytes;
static CanFrame F(uint16_t id, Bytes b) {
    CanFrame f = {id, (uint8_t)b.size(), {0, 0, 0, 0, 0, 0, 0, 0}};
    for (size_t i = 0; i < b.size(); i++) f.data[i] = b[i];
    return f;
}
static bool same(const CanFrame& f, uint16_t id, Bytes b) {
    return f.id == id && f.dlc == b.size() && memcmp(f.data, b.data(), b.size()) == 0;
}

struct FakeCan : CanPort {
    std::deque<CanFrame> rx;
    std::vector<CanFrame> tx;
    bool blocked = false, error = false;
    bool receive(CanFrame& f) override { if (rx.empty()) return false; f = rx.front(); rx.pop_front(); return true; }
    bool send(const CanFrame& f) override { if (blocked) return false; tx.push_back(f); return true; }
    uint8_t transmitErrors() override { return 0; }
    uint8_t receiveErrors() override { return 0; }
    bool hasError() override { return error; }
};
struct FakeOutput : OutputPort {
    uint8_t state = 9; int calls = 0; bool works = true;
    bool set(uint8_t s) override { calls++; if (!works) return false; state = s; return true; }
    uint8_t get() override { return state; }
};
// Stand-in for WP4. It holds one record and answers what the test scripts. It is not
// a copy of Lucho's rules and must not be used on the board.
struct FakeStore : CommandStore {
    Decision next = STORED_NEW; uint8_t nextError = 0;
    StoredCommand cmd{}; bool pending = false, have = false, done = false, saveWorks = true, fault = false;
    Bytes result; uint32_t resets = 0; int offers = 0;
    Decision offer(uint8_t t, uint8_t id, const uint8_t* p, uint8_t n, uint8_t& e) override {
        offers++;
        if (next == REFUSED) e = nextError;
        if (next == STORED_NEW) {
            cmd.type = t; cmd.msgId = id; cmd.length = n; memcpy(cmd.payload, p, n);
            pending = have = true; done = false;
        }
        return next;
    }
    Pending takePending(StoredCommand& c) override {
        if (fault) return FAULT;
        if (!pending) return NOTHING;
        c = cmd; pending = false; return READY;
    }
    bool saveResult(uint8_t, const uint8_t* r, uint8_t n) override {
        if (!saveWorks) return false;
        result.assign(r, r + n); done = true; return true;
    }
    Lookup findResult(uint8_t id, uint8_t* r, uint8_t& n, uint8_t& last) override {
        if (!have || id != cmd.msgId) return UNKNOWN;
        if (!done) return BUSY;
        memcpy(r, result.data(), result.size()); n = (uint8_t)result.size();
        last = (uint8_t)(frameCount(cmd.length) - 1); return FOUND;
    }
    uint8_t lastMsgId() override { return have ? cmd.msgId : 0xFF; }
    uint16_t pendingRecords() override { return have && !done ? 1 : 0; }
    uint32_t resetCount() override { return resets; }
    uint32_t storageErrors() override { return 0; }
    bool damaged() override { return fault; }
};

struct Bench {
    FakeCan can; FakeStore store; FakeOutput out; UnoNode node; uint32_t t = 0;
    bool answerTm = true;     // play the STM32 and confirm TM frames
    std::vector<CanFrame> log;
    Bench() : node(can, store, out) {}
    void boot() { node.begin(t); }
    // Lets `ms` milliseconds pass in 1 ms steps.
    void run(uint32_t ms) {
        for (uint32_t i = 0; i < ms; i++) {
            t++;
            node.poll(t);
            for (CanFrame f : can.tx) {
                log.push_back(f);
                if (!answerTm) continue;
                if (f.id == 0x212) { total = f.data[5]; can.rx.push_back(F(0x120, {f.data[1], 0xFF, 0})); }
                if (f.id == 0x213) {
                    can.rx.push_back(F(0x120, {f.data[0], f.data[1], 0}));
                    if (f.data[1] == total - 1) can.rx.push_back(F(0x120, {f.data[0], 0xFE, 0}));
                }
            }
            can.tx.clear();
        }
    }
    uint8_t total = 0;
    void give(CanFrame f, uint32_t ms = 3) { can.rx.push_back(f); run(ms); }
    // Everything sent, without heartbeats.
    std::vector<CanFrame> sent() {
        std::vector<CanFrame> v;
        for (auto& f : log) if (f.id != 0x301) v.push_back(f);
        log.clear();
        return v;
    }
    // Sends a complete message the way the STM32 does.
    void message(uint8_t type, uint8_t id, const Bytes& p) {
        uint16_t crc = messageCrc(type, id, p.data(), (uint8_t)p.size());
        give(makeStart(0x100, type == 7 ? 1 : 3, id, (uint8_t)p.size(), crc));
        for (uint8_t s = 0; s < frameCount((uint8_t)p.size()); s++) give(makeData(0x101, id, s, p.data(), (uint8_t)p.size()));
    }
};
static int count(const std::vector<CanFrame>& v, uint16_t id) { int n = 0; for (auto& f : v) n += f.id == id; return n; }
static bool has(const std::vector<CanFrame>& v, uint16_t id, Bytes b) { for (auto& f : v) if (same(f, id, b)) return true; return false; }

static const CanFrame START_A = F(0x100, {1, 1, 3, 0, 3, 1, 0xDE, 0xA2});
static const CanFrame DATA_A = F(0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 0x07});

static void testProtection() {
    CHECK(codec::crc16((const uint8_t*)"123456789", 9) == 0x29B1);
    CHECK(codec::hamming_encode(0x00) == 0x0000); CHECK(codec::hamming_encode(0x01) == 0x1007);
    CHECK(codec::hamming_encode(0x03) == 0x001E); CHECK(codec::hamming_encode(0x41) == 0x1484);
    CHECK(codec::hamming_encode(0xFF) == 0x0F77);
    uint8_t b;
    CHECK(codec::hamming_decode(0x1494, b) == HammingStatus::CORRECTED && b == 0x41);
    CHECK(codec::hamming_decode(0x1485, b) == HammingStatus::CORRECTED && b == 0x41);
    CHECK(codec::hamming_decode(0x1487, b) == HammingStatus::UNCORRECTABLE);
    int bad = 0;  // every byte, every single and every double bit error, unused bits
    for (int v = 0; v < 256; v++) {
        const uint16_t w = codec::hamming_encode((uint8_t)v);
        if (codec::hamming_decode(w, b) != HammingStatus::OK || b != v) bad++;
        for (int i = 0; i < 13; i++) {
            if (codec::hamming_decode(w ^ (1 << i), b) != HammingStatus::CORRECTED || b != v) bad++;
            for (int j = i + 1; j < 13; j++) if (codec::hamming_decode(w ^ (1 << i) ^ (1 << j), b) != HammingStatus::UNCORRECTABLE) bad++;
        }
        for (int i = 13; i < 16; i++) if (codec::hamming_decode(w ^ (1 << i), b) != HammingStatus::UNCORRECTABLE) bad++;
    }
    CHECK(bad == 0);
}

static void testCommandCheck() {
    auto c = [](uint8_t type, Bytes p) { return checkCommand(type, p.data(), (uint8_t)p.size()); };
    CHECK(c(1, {1}) == 0); CHECK(c(1, {2}) == 0); CHECK(c(1, {3, 0, 1}) == 0); CHECK(c(1, {4, 0}) == 0); CHECK(c(1, {5}) == 0);
    CHECK(c(1, {6}) == 0x06); CHECK(c(1, {0}) == 0x06);
    CHECK(c(1, {1, 0}) == 0x04); CHECK(c(1, {3, 0}) == 0x04);
    CHECK(c(1, {3, 1, 1}) == 0x15); CHECK(c(1, {3, 0, 2}) == 0x15); CHECK(c(1, {4, 1}) == 0x15);
    CHECK(c(7, {'A', 'z', '9'}) == 0); CHECK(c(7, {'A', ' '}) == 0x0A);
}

// Every answer and every result must be what Simon's simulated boards give:
// check_command() and carry_out() in his fake_STM32.py. The commands come in the same order.
static void testAgainstSimon() {
    FakeCan can; FakeStore store; FakeOutput out;
    Diagnostics diagnostics; TcReceiver receiver(diagnostics);
    Telemetry telemetry(can, store, diagnostics, receiver);
    CommandExecutor executor(out, store, diagnostics, telemetry);
    telemetry.begin(0); executor.begin();
    int otherAnswer = 0, otherResult = 0, executed = 0;
    for (const SimonCommand& s : SIMON_COMMANDS) {
        if (checkCommand(s.type, s.payload, s.length) != s.error) otherAnswer++;
        if (s.error != 0) continue;
        StoredCommand command{};
        command.type = s.type; command.length = s.length;
        memcpy(command.payload, s.payload, s.length);
        uint8_t result[icd::MAX_RESULT];
        const uint8_t n = executor.execute(command, result);
        if (n != s.resultLength || memcmp(result, s.result, n) != 0) otherResult++;
        executed++;
    }
    CHECK(otherAnswer == 0); CHECK(otherResult == 0); CHECK(executed > 60);
}

static void testReferenceA() {
    Bench b; b.boot(); b.run(2);
    b.give(START_A); b.give(DATA_A, 40);
    auto s = b.sent();
    std::vector<std::pair<uint16_t, Bytes>> want = {
        {0x110, {1, 0xFF, 0}}, {0x110, {1, 0, 0}}, {0x113, {1, 0, 0}}, {0x112, {1, 0, 0}},
        {0x212, {1, 1, 3, 0, 4, 2, 0x46, 0x45}}, {0x213, {1, 0, 0, 0, 0, 0x1E, 0, 0}}, {0x213, {1, 1, 0x10, 0x07}}};
    CHECK(s.size() == want.size());
    for (size_t i = 0; i < want.size() && i < s.size(); i++) CHECK(same(s[i], want[i].first, want[i].second));
    CHECK(b.out.state == 1);
    b.give(F(0x103, {1}), 40);  // RESULT_REQ: result again, no second execution
    s = b.sent();
    CHECK(s.size() == 4 && s[0].id == 0x112 && s[1].id == 0x212);
    CHECK(b.out.calls == 2);  // start-up and one execution
}

static void testReferenceB() {
    Bench b; b.boot(); b.run(2);
    b.give(F(0x100, {1, 2, 1, 0, 4, 2, 0x63, 0x89}));
    b.give(F(0x101, {2, 0, 0x14, 0x84, 0x13, 0x04, 0x06, 0x18}));
    b.give(F(0x101, {2, 1, 0x05, 0x50}), 40);
    CHECK((b.store.result == Bytes{0, 0, 0, 4, 0xF8, 0x8A}));
    b.sent();
    Bytes text; for (int i = 0; i < 100; i++) text.push_back((uint8_t)('0' + i % 10));
    CHECK(messageCrc(7, 3, text.data(), 100) == 0x5B61);
    CHECK(same(makeStart(0x100, 1, 3, 100, 0x5B61), 0x100, {1, 3, 1, 0, 0x64, 0x22, 0x5B, 0x61}));
    CHECK(same(makeData(0x101, 3, 0, text.data(), 100), 0x101, {3, 0, 3, 3, 0x13, 4, 0x13, 0x1A}));
    CHECK(same(makeData(0x101, 3, 33, text.data(), 100), 0x101, {3, 0x21, 0x13, 0x4F}));
    b.message(7, 3, text); b.run(40);
    CHECK(count(b.sent(), 0x110) == 35);
    CHECK((b.store.result == Bytes{0, 0, 0, 0x64, 0xE3, 0x31}));
}

static void testReferenceC() {
    Bench b; b.store.resets = 1; b.boot();
    b.can.rx.push_back(F(0x300, {0, 0xFF, 0, 0}));
    for (int i = 0; i < 5; i++) { b.run(1000); b.can.rx.push_back(F(0x300, {0, 0xFF, 0, 0})); }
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
    Bench b; b.boot(); b.run(2);
    b.give(START_A); b.give(START_A);
    auto s = b.sent();
    CHECK(s.size() == 2 && same(s[1], 0x110, {1, 0xFF, 1}));  // repeated START
    b.give(F(0x101, {2, 0, 0, 0x1E, 0, 0, 0x10, 7}));
    CHECK(b.sent().empty());                                  // wrong MSG_ID: ignored
    b.give(F(0x101, {1, 0, 0, 0x1E}));
    CHECK(has(b.sent(), 0x111, {1, 0, 4}));                   // wrong frame length
    b.give(DATA_A, 40); b.sent();
    b.give(DATA_A);
    CHECK(has(b.sent(), 0x110, {1, 0, 1}));                   // last ACK lost: segment repeated
    CHECK(b.store.offers == 1);

    b.give(F(0x101, {9, 0, 0x10, 7}));
    CHECK(has(b.sent(), 0x111, {9, 0xFF, 3}));                // data without START

    b.give(F(0x100, {2, 5, 3, 0, 3, 1, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 5}));
    b.give(F(0x100, {1, 5, 7, 0, 3, 1, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 0x0F}));
    b.give(F(0x100, {1, 5, 3, 0, 3, 2, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 4}));
    b.give(F(0x100, {1, 5, 3, 0, 0, 0, 0, 0}));    CHECK(has(b.sent(), 0x111, {5, 0xFF, 4}));
    b.give(F(0x100, {1, 5, 1, 0, 101, 34, 0, 0})); CHECK(has(b.sent(), 0x111, {5, 0xFF, 4}));
    b.give(F(0x100, {1, 0xFF, 3, 0, 1, 1, 0, 0})); CHECK(b.sent().empty());

    // Sequence rules inside a longer message, then the 2 s timeout.
    Bytes p; for (int i = 0; i < 9; i++) p.push_back((uint8_t)('a' + i));
    b.give(makeStart(0x100, 1, 6, 9, messageCrc(7, 6, p.data(), 9)));
    b.give(makeData(0x101, 6, 0, p.data(), 9)); b.sent();
    b.give(makeData(0x101, 6, 2, p.data(), 9)); CHECK(has(b.sent(), 0x111, {6, 1, 3}));  // segment missing
    b.give(makeData(0x101, 6, 0, p.data(), 9)); CHECK(has(b.sent(), 0x110, {6, 0, 1}));  // identical
    Bytes q = p; q[0] = 'x';
    b.give(makeData(0x101, 6, 0, q.data(), 9)); CHECK(has(b.sent(), 0x111, {6, 1, 3}));  // different
    b.give(F(0x100, {1, 7, 3, 0, 1, 1, 0, 0})); CHECK(has(b.sent(), 0x111, {7, 0xFF, 7}));
    b.run(2000);
    CHECK(has(b.sent(), 0x111, {6, 0xFE, 9}));
    b.message(7, 6, p); b.run(40);
    CHECK(has(b.sent(), 0x113, {6, 2, 0}));                   // works again afterwards

    b.message(1, 8, {6}); b.run(10);
    CHECK(has(b.sent(), 0x111, {8, 0xFE, 6}));                // invalid command: never saved
    CHECK(b.store.offers == 2);
}

static void testStoreAnswers() {
    Bench b; b.boot(); b.run(2);
    b.give(START_A); b.give(DATA_A, 40); b.sent();
    b.store.next = CommandStore::STORED_DUPLICATE;
    b.give(START_A); b.give(DATA_A, 40);
    auto s = b.sent();
    CHECK(has(s, 0x113, {1, 0, 1})); CHECK(count(s, 0x112) == 1 && count(s, 0x212) == 1);
    CHECK(b.out.calls == 2);                                  // not executed again
    b.store.next = CommandStore::REFUSED; b.store.nextError = 0x16;
    b.give(START_A); b.give(DATA_A, 40);
    s = b.sent();
    CHECK(has(s, 0x111, {1, 0xFE, 0x16})); CHECK(count(s, 0x113) == 0);
    b.give(F(0x103, {9})); CHECK(has(b.sent(), 0x111, {9, 0xFE, 0x16}));  // unknown ID

    Bench c; c.boot(); c.run(2); c.store.saveWorks = false;  // result not saved: not announced
    c.give(START_A); c.give(DATA_A, 40);
    CHECK(count(c.sent(), 0x112) == 0);
    c.give(F(0x103, {1})); CHECK(has(c.sent(), 0x111, {1, 0xFE, 7}));     // busy
}

static void testRecoveryAfterReset() {
    Bench b; uint8_t e = 0; const uint8_t on[3] = {3, 0, 1};
    b.store.offer(1, 4, on, 3, e); b.store.resets = 1;
    b.boot(); b.run(40);
    auto s = b.sent();
    CHECK(b.out.state == 1); CHECK(count(s, 0x112) == 1 && has(s, 0x112, {4, 0, 0}));

    Bench c; c.store.offer(1, 4, on, 3, e); c.store.fault = true;  // damaged record
    c.boot(); c.run(40);
    CHECK(c.out.state == 0); CHECK(count(c.sent(), 0x112) == 0);
    c.give(F(0x102, {})); s = c.sent();
    CHECK(!s.empty() && s[0].id == 0x210 && s[0].data[0] == 2 && s[0].data[2] == 0x0D);
}

static void testCommands() {
    Bench b; b.boot(); b.run(500);
    b.message(1, 1, {1}); b.run(40); CHECK((b.store.result == Bytes{0, 1}));
    b.message(1, 2, {4, 0}); b.run(40); CHECK((b.store.result == Bytes{0, 4, 0, 0}));
    b.message(1, 3, {5}); b.run(60); CHECK(b.store.result.size() == 22 && b.store.result[1] == 5);
    b.out.works = false;
    b.message(1, 4, {3, 0, 1}); b.run(40); CHECK((b.store.result == Bytes{2, 3, 8}));

    // ICD example: healthy, ready, 120 s, no pending records.
    Bench c; c.boot();
    for (int i = 0; i < 120; i++) { c.can.rx.push_back(F(0x300, {0, 0, 0, 0})); c.run(1000); }
    c.run(100);  // let housekeeping finish
    c.message(1, 1, {2}); c.run(40);
    CHECK((c.store.result == Bytes{0, 2, 0, 1, 0, 120, 0, 0}));
}

static void testHeartbeat() {
    Bench b; b.boot(); b.run(3500);
    int n = count(b.log, 0x301);
    CHECK(n == 3);
    CHECK(has(b.log, 0x301, {0, 0xFF, 0, 1}));
    b.log.clear(); b.run(1000);
    CHECK(has(b.log, 0x301, {1, 0xFF, 0, 4}));  // STM32 silent for 3 s: placeholder rule P-06
}

static void testSenderRetries() {
    Bench b; b.answerTm = false; b.boot(); b.run(2);
    b.give(START_A); b.give(DATA_A, 1500);
    auto s = b.sent();
    CHECK(count(s, 0x212) == 4);                 // 4 attempts, then stop
    b.give(F(0x103, {1}), 10); b.sent();         // result can still be requested
    b.give(F(0x120, {1, 0xFF, 0})); b.give(F(0x120, {1, 0, 0}));
    b.give(F(0x121, {1, 1, 2}));                 // NACK for segment 1: repeat it
    CHECK(count(b.sent(), 0x213) == 3);
    b.give(F(0x120, {1, 1, 0})); b.run(1990);
    CHECK(count(b.sent(), 0x212) == 0);
    b.run(30);                                   // no final TM_ACK in 2 s: whole message again
    CHECK(count(b.sent(), 0x212) == 1);
    b.give(F(0x121, {1, 0xFE, 0x13}), 600);      // ID conflict: do not retry
    CHECK(count(b.sent(), 0x212) == 0);
}

static void testFaultInjection() {
    Bench b; b.boot(); b.run(2);
    const CanFrame startText = F(0x100, {1, 2, 1, 0, 4, 2, 0x63, 0x89});
    const CanFrame data0 = F(0x101, {2, 0, 0x14, 0x84, 0x13, 0x04, 0x06, 0x18});
    const CanFrame data1 = F(0x101, {2, 1, 0x05, 0x50});
    b.node.faults().arm(FAULT_FLIP_BITS, 0, 0, 0x0001, 1);    // 1484 -> 1485
    b.give(startText); b.give(data0); b.give(data1, 40);
    CHECK((b.store.result == Bytes{0, 0, 0, 4, 0xF8, 0x8A}));
    b.sent(); b.give(F(0x102, {}));
    auto s = b.sent(); CHECK(!s.empty() && s[0].data[5] == 1);  // one corrected codeword
    b.run(60); b.sent();

    b.node.faults().arm(FAULT_FLIP_BITS, 0, 0, 0x0003, 1);    // 1484 -> 1487
    b.give(startText); b.give(data0);
    CHECK(has(b.sent(), 0x111, {2, 0, 2}));
    b.give(data0); CHECK(has(b.sent(), 0x110, {2, 0, 0}));    // retry succeeds
    b.give(data1, 40); b.sent();

    int offers = b.store.offers;
    b.node.faults().arm(FAULT_MESSAGE_CRC, 0, 0, 0x0001, 1);  // DEA2 -> DEA3
    b.give(START_A); b.give(DATA_A, 40);
    CHECK(has(b.sent(), 0x111, {1, 0xFE, 1})); CHECK(b.store.offers == offers);

    b.node.faults().arm(FAULT_LOSE_ACK_STORED, 0, 0, 0, 1);
    b.give(START_A); b.give(DATA_A, 40); CHECK(count(b.sent(), 0x113) == 0);
    int calls = b.out.calls; b.store.next = CommandStore::STORED_DUPLICATE;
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
    Bench b; uint8_t e = 0; const uint8_t on[3] = {3, 0, 1};
    b.store.offer(1, 4, on, 3, e); b.can.blocked = true;
    b.boot(); b.run(3000);
    CHECK(b.out.state == 1);             // a saved command runs without a working bus
    b.can.blocked = false; b.run(1100); b.log.clear();
    b.give(F(0x103, {4}), 40);
    CHECK(has(b.sent(), 0x112, {4, 0, 0}));
}

int main() {
    testProtection(); testCommandCheck(); testAgainstSimon(); testReferenceA(); testReferenceB(); testReferenceC();
    testReceptionErrors(); testStoreAnswers(); testRecoveryAfterReset(); testCommands();
    testHeartbeat(); testSenderRetries(); testFaultInjection(); testBlockedBus();
    printf("Program tests: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
