// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// wp4_store with Lucho's real code and his fake memory.
#include <vector>
#include "../check.h"
#include "../../wp4_lucho/fake_memory.h"
#include "../../../src/wp3_abhi/program/wp4_store.h"

static bool isNew(Answer a) { return a.ack && a.code == 0; }
static bool isDuplicate(Answer a) { return a.ack && a.code == 1; }
static void provision(Memory& m) { Fdir f(m, NODE_NANO); f.recover(); CHECK(f.provision()); }
static const std::vector<uint8_t> ON = {3, 0, 1};

static void testFailures() {
    { FakeMemory m(false); provision(m); Wp4Store s(m); s.begin();  // "started" cannot be saved
      Record c;
      CHECK(isNew(s.offer(1, 1, ON.data(), 3)));
      m.failNextWrite = true;
      CHECK(s.takePending(c) == CommandStore::FAULT);
      CHECK(isDuplicate(s.offer(1, 1, ON.data(), 3)));
      CHECK(s.takePending(c) == CommandStore::READY && c.id == 1 && c.payloadLength == 3 && !memcmp(c.payload, ON.data(), 3));
      CHECK(s.takePending(c) == CommandStore::NOTHING); }
    { FakeMemory m(false); provision(m); Wp4Store s(m); s.begin();  // result cannot be saved
      Record c; const uint8_t r[4] = {0, 3, 0, 1};
      s.offer(1, 1, ON.data(), 3); s.takePending(c);
      m.failAllWrites = true;
      CHECK(!s.saveResult(1, r, 4) && s.counters().storageErrors == 3 && s.pendingRecords() == 1); }
}

// What the store knows after a restart. The message has 2 segments, so the last one is 1.
static void testRestart() {
    const uint8_t text[4] = {'A', '1', 'b', 'Z'}, done[6] = {0, 0, 0, 4, 0xF8, 0x8A};
    uint8_t r[icd::MAX_RESULT], n = 0, last = 0; Record c;
    FakeMemory m(false);
    { Wp4Store s(m); CHECK(!s.begin() && s.damaged()); }      // not prepared
    provision(m);
    { Wp4Store s(m); CHECK(s.begin() && !s.damaged() && s.lastMsgId() == 0xFF);
      CHECK(s.takePending(c) == CommandStore::NOTHING); s.offer(7, 2, text, 4); }
    { Wp4Store s(m); CHECK(s.begin() && s.lastMsgId() == 2);  // STORED
      CHECK(s.findResult(2, r, n, last) == 0x07);
      CHECK(s.takePending(c) == CommandStore::READY && c.type == 7 && c.payloadLength == 4); }
    { Wp4Store s(m); s.begin();                               // PROCESSING: once more
      CHECK(s.takePending(c) == CommandStore::READY && s.saveResult(2, done, 6)); }
    Wp4Store s(m); s.begin();                                 // COMPLETED
    CHECK(s.takePending(c) == CommandStore::NOTHING);
    CHECK(s.findResult(2, r, n, last) == 0 && n == 6 && !memcmp(r, done, 6) && last == 1);
}

int main() {
    testFailures(); testRestart();
    return report("Module wp4_store");
}
