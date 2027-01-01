// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Tests the Uno program together with Lucho's real WP4 code, on his fake memory and on
// the Uno EEPROM functions with a simulated EEPROM. A restart makes new objects on the
// same memory.
#include <stdio.h>
#include <string.h>
#include <memory>
#include <vector>
#include "wp4/fake_memory.h"
#include "../src/uno_eeprom.h"
#include "../src/uno_node.h"
#include "../src/wp4_store.h"

SimulatedEeprom EEPROM;
static int checks = 0, failures = 0;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
typedef std::vector<uint8_t> Bytes;

struct Can : CanPort {
    std::vector<CanFrame> rx, tx;
    bool receive(CanFrame& f) override { if (rx.empty()) return false; f = rx[0]; rx.erase(rx.begin()); return true; }
    bool send(const CanFrame& f) override { tx.push_back(f); return true; }
    uint8_t transmitErrors() override { return 0; }
    uint8_t receiveErrors() override { return 0; }
    bool hasError() override { return false; }
};
struct Output : OutputPort {
    uint8_t state = 0; int sets = 0;
    bool set(uint8_t s) override { state = s; sets++; return true; }
    uint8_t get() override { return state; }
};

static bool provision(Memory& m) { Fdir f(m, NODE_NANO); f.recover(); return f.provision(); }

// One Uno between two restarts.
struct Uno {
    Can can; Output out; Wp4Store store; UnoNode node; uint32_t t = 0; uint8_t total = 0;
    std::vector<CanFrame> sent;
    bool ok;
    explicit Uno(Memory& m) : store(m), node(can, store, out) { ok = store.begin(); node.begin(0); }
    void run(uint32_t ms) {
        while (ms--) {
            node.poll(++t);
            for (CanFrame f : can.tx) {  // play the STM32 and confirm every TM frame
                sent.push_back(f);
                if (f.id == 0x212) { total = f.data[5]; can.rx.push_back(CanFrame{0x120, 3, {f.data[1], 0xFF, 0}}); }
                if (f.id == 0x213) {
                    can.rx.push_back(CanFrame{0x120, 3, {f.data[0], f.data[1], 0}});
                    if (f.data[1] == total - 1) can.rx.push_back(CanFrame{0x120, 3, {f.data[0], 0xFE, 0}});
                }
            }
            can.tx.clear();
        }
    }
    void frames(uint8_t type, uint8_t id, const Bytes& p) {
        const uint8_t n = (uint8_t)p.size();
        can.rx.push_back(makeStart(0x100, type == 7 ? 1 : 3, id, n, messageCrc(type, id, p.data(), n)));
        for (uint8_t s = 0; s < frameCount(n); s++) can.rx.push_back(makeData(0x101, id, s, p.data(), n));
    }
    void command(uint8_t type, uint8_t id, const Bytes& p) { sent.clear(); frames(type, id, p); run(60); }
    void ask(uint8_t id) { sent.clear(); can.rx.push_back(CanFrame{0x103, 1, {id}}); run(30); }
    bool has(uint16_t id, Bytes b) const {
        for (auto& f : sent) if (f.id == id && f.dlc == b.size() && !memcmp(f.data, b.data(), b.size())) return true;
        return false;
    }
    int count(uint16_t id) const { int n = 0; for (auto& f : sent) n += f.id == id; return n; }
};
static const Bytes ON = {3, 0, 1}, OFF = {3, 0, 0}, PING = {1};

static void testNormal(Memory& m) {
    CHECK(provision(m));
    { Uno n(m);
      CHECK(n.ok && !n.store.damaged() && n.store.lastMsgId() == 0xFF && n.store.pendingRecords() == 0);
      CHECK(n.store.resetCount() == 1);
      n.command(1, 0, ON);                       // the first ID, 00
      CHECK(n.has(0x113, {0, 0, 0}) && n.has(0x112, {0, 0, 0}));
      CHECK(n.out.state == 1 && n.store.lastMsgId() == 0 && n.count(0x212) == 1);
      n.command(1, 0, ON);                       // duplicate: result again, not executed again
      CHECK(n.out.sets == 2 && n.count(0x212) == 1);
      n.command(1, 0, OFF);
      CHECK(n.has(0x111, {0, 0xFE, 0x13}) && n.out.state == 1);
      Bytes text; for (int i = 0; i < 100; i++) text.push_back((uint8_t)('0' + i % 10));
      n.command(7, 9, text);
      CHECK(n.count(0x212) == 1 && n.store.pendingRecords() == 0);
      n.command(1, 4, PING);
      CHECK(n.has(0x111, {4, 0xFE, 0x16}));      // stale
      n.ask(5); CHECK(n.has(0x111, {5, 0xFE, 0x16})); }
    { Uno n(m);                                  // restart after a finished command
      n.run(20);
      CHECK(n.ok && n.store.lastMsgId() == 9 && n.store.resetCount() == 2 && n.count(0x212) == 0);
      n.ask(9);
      bool lastSegment = false;
      for (auto& f : n.sent) lastSegment = lastSegment || (f.dlc == 3 && f.data[0] == 9 && f.data[1] == 0 && f.data[2] == 33);
      CHECK(lastSegment && n.count(0x212) == 1); }
}

// Finds the saved ID after a restart, for every possible ID.
static void testEveryId() {
    FakeMemory m(false); provision(m);
    int wrong = 0;
    for (int id = 0; id <= 254; id++) {
        { Uno n(m); n.command(1, (uint8_t)id, PING); }
        Uno n(m); if (n.store.lastMsgId() != id) wrong++;
    }
    CHECK(wrong == 0);
}

static void testRestartStates() {
    for (int processing = 0; processing < 2; processing++) {
        FakeMemory m(false); provision(m);
        { Fdir f(m, NODE_NANO); f.recover(); f.accept(3, 1, ON.data(), 3); if (processing) f.markProcessing(3); }
        Uno n(m);
        CHECK(n.store.pendingRecords() == 1 && n.store.lastMsgId() == 3);
        n.run(30);
        CHECK(n.out.state == 1 && n.count(0x212) == 1 && n.store.pendingRecords() == 0);
    }
}

static void testFailures() {
    { FakeMemory m(false); Uno n(m);             // never provisioned
      CHECK(!n.ok && n.store.damaged() && n.store.lastMsgId() == 0xFF);
      n.command(1, 1, ON);
      CHECK(n.has(0x111, {1, 0xFE, 0x0D}) && n.out.state == 0);
      n.ask(1); CHECK(n.has(0x111, {1, 0xFE, 0x0D})); }
    { FakeMemory m(false); provision(m); { Uno n(m); n.command(1, 1, ON); }
      m.cells[1][20] ^= 1; m.cells[0][20] ^= 1;   // damaged while switched off
      Uno n(m); CHECK(!n.ok && n.store.damaged()); n.run(20); CHECK(n.out.state == 0); }
    { FakeMemory m(false); provision(m); Wp4Store s(m); s.begin();  // "started" cannot be saved
      uint8_t e = 0; StoredCommand c;
      CHECK(s.offer(1, 1, ON.data(), 3, e) == CommandStore::STORED_NEW);
      m.failNextWrite = true;
      CHECK(s.takePending(c) == CommandStore::FAULT);
      CHECK(s.offer(1, 1, ON.data(), 3, e) == CommandStore::STORED_DUPLICATE);
      CHECK(s.takePending(c) == CommandStore::READY && c.msgId == 1 && c.length == 3 && !memcmp(c.payload, ON.data(), 3));
      CHECK(s.takePending(c) == CommandStore::NOTHING); }
    { FakeMemory m(false); provision(m); Wp4Store s(m); s.begin();  // result cannot be saved
      uint8_t e = 0; StoredCommand c; const uint8_t r[4] = {0, 3, 0, 1};
      s.offer(1, 1, ON.data(), 3, e); s.takePending(c);
      m.failAllWrites = true;
      CHECK(!s.saveResult(1, r, 4) && s.storageErrors() == 3 && s.pendingRecords() == 1); }
    { FakeMemory m(false); provision(m); Uno n(m); n.run(5);  // the same through the program
      m.failAllWrites = true; n.command(1, 1, ON);
      CHECK(n.has(0x111, {1, 0xFE, 0x0D}) && n.out.state == 0);
      m.failAllWrites = false; n.command(1, 1, ON);
      CHECK(n.out.state == 1 && n.count(0x212) == 1); }
}

// The message arrives twice in a row: executed once, never stuck.
static void testRepeatWhileBusy() {
    FakeMemory m(false); provision(m); Uno n(m); n.run(5);
    n.frames(1, 1, ON); n.command(1, 1, ON);
    CHECK(n.out.sets == 2 && n.store.pendingRecords() == 0 && n.count(0x213) > 0);  // 2: reset state and ON
}

// Cuts the power after every possible number of written bytes. The STM32 repeats the
// message after the restart. In the end the command is done and the memory is healthy.
static void testPowerCuts() {
    int bad = 0, cut = 0;
    for (;; cut++) {
        FakeMemory m(false); provision(m); { Uno n(m); n.command(1, 1, OFF); }
        bool finished;
        { Uno n(m); m.bytesUntilPowerCut = cut; n.command(1, 2, ON); finished = m.bytesUntilPowerCut != 0; }
        m.bytesUntilPowerCut = -1;
        Uno n(m);
        if (!n.ok) bad++;
        n.command(1, 2, ON);
        Bytes r(22); uint8_t len = 0, last = 0;
        if (n.store.findResult(2, r.data(), len, last) != CommandStore::FOUND || len != 4 || r[0] != 0 || r[3] != 1) bad++;
        if (n.count(0x212) < 1) bad++;
        if (finished) break;
    }
    CHECK(bad == 0);
    CHECK(cut > 3 * 137);  // three saves for one command
}

static void testEeprom() {
    EEPROM = SimulatedEeprom();
    UnoEeprom e;
    testNormal(e);
    CHECK(!EEPROM.outside && EEPROM.cell[288] == 0xFF);
    const uint8_t one = 0x5A; uint8_t back = 0;
    const int at[4] = {0, 136, 272, 280}, size[4] = {136, 136, 8, 8};
    for (uint8_t s = 0; s < 4; s++) {
        CHECK(e.write(s, 0, &one, 1) && EEPROM.cell[at[s]] == 0x5A);
        CHECK(e.write(s, (uint8_t)(size[s] - 1), &one, 1) && EEPROM.cell[at[s] + size[s] - 1] == 0x5A);
        CHECK(!e.write(s, (uint8_t)size[s], &one, 1) && !e.read(s, (uint8_t)(size[s] - 1), &back, 2));
        CHECK(e.prepare(s));
    }
    CHECK(!e.write(4, 0, &one, 1) && !e.read(4, 0, &back, 1) && !e.prepare(4));
    const int before = EEPROM.writes;
    CHECK(e.write(0, 0, &one, 1) && EEPROM.writes == before);  // unchanged: not written
    EEPROM.brokenCell = 5;
    const uint8_t other = (uint8_t)~EEPROM.cell[5];
    CHECK(!e.write(0, 5, &other, 1));                          // reported as failed
}

// The saved bytes must stay the same as long as LAYOUT_VERSION stays the same. Otherwise a board
// would read data of an older program wrongly.
static void testLayout() {
    static UnoEeprom memory;
    memset(EEPROM.cell, 0xFF, sizeof(EEPROM.cell));
    CHECK(provision(memory));
    { Uno n(memory); n.command(1, 5, ON); CHECK(n.has(0x112, {5, 0, 0})); }
    // Not CRC-16: each slot ends with its own CRC-16, which would hide every difference.
    uint32_t image = 2166136261UL;  // FNV-1a
    for (int a = 0; a < 288; a++) image = (image ^ EEPROM.cell[a]) * 16777619UL;
    CHECK(LAYOUT_VERSION == 1);  // a new version: put the new value of `image` below
    if (image != 0x1DC484F4UL) {
        CHECK(!"WP4 saves other bytes than before with the same LAYOUT_VERSION. Ask Lucho");
        printf("image is now 0x%08lX\n", (unsigned long)image);
    }
    // Data of another layout version is refused, not used: every command gets NACK 0D.
    for (int slot = 0; slot < 2; slot++) {
        uint8_t* box = &EEPROM.cell[slot * RECORD_SIZE];
        box[1] = LAYOUT_VERSION + 1;
        const uint16_t crc = crc16(box + 1, RECORD_SIZE - 3);
        box[RECORD_SIZE - 2] = (uint8_t)(crc >> 8); box[RECORD_SIZE - 1] = (uint8_t)crc;
    }
    Uno n(memory);
    CHECK(!n.ok && n.store.damaged());
    n.command(1, 6, PING);
    CHECK(n.has(0x111, {6, 0xFE, 0x0D}) && n.count(0x113) == 0);
}

int main() {
    testLayout();
    FakeMemory fake(false);
    testNormal(fake); testEeprom(); testEveryId(); testRestartStates(); testFailures();
    testRepeatWhileBusy(); testPowerCuts();
    printf("Storage tests: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
