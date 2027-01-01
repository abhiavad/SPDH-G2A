// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Stand-ins for the CAN bus, the output pin and the storage, for the tests on a computer.
#pragma once
#include <deque>
#include "frames.h"
#include "../../src/wp3_abhi/program/interfaces.h"

struct FakeCan : CanPort {
    std::deque<CanFrame> rx;    // on their way to the program
    std::vector<CanFrame> tx;   // sent by the program
    bool blocked = false, error = false;
    uint8_t tec = 0, rec = 0;
    bool receive(CanFrame& f) override { if (rx.empty()) return false; f = rx.front(); rx.pop_front(); return true; }
    bool send(const CanFrame& f) override { if (blocked) return false; tx.push_back(f); return true; }
    uint8_t transmitErrors() override { return tec; }
    uint8_t receiveErrors() override { return rec; }
    bool hasError() override { return error; }
};

struct FakeOutput : OutputPort {
    uint8_t state = 9; int calls = 0; bool works = true;
    bool set(uint8_t s) override { calls++; if (!works) return false; state = s; return true; }
    uint8_t get() override { return state; }
};

struct FakeLog : ProblemLog {
    std::vector<ProblemReport> reports;
    void add(const ProblemReport& r) override { reports.push_back(r); }
};

// Stand-in for WP4. It holds one record and answers what the test scripts. It is not
// a copy of Lucho's rules and must not be used on the board.
struct FakeStore : CommandStore {
    Answer next = {true, 0};
    Record cmd{}; bool pending = false, have = false, done = false, saveWorks = true, fault = false;
    Bytes result; Counters wp4{}; int offers = 0;
    Answer offer(uint8_t t, uint8_t id, const uint8_t* p, uint8_t n) override {
        offers++;
        if (next.ack && next.code == 0) {
            cmd.type = t; cmd.id = id; cmd.payloadLength = n; memcpy(cmd.payload, p, n);
            pending = have = true; done = false;
        }
        return next;
    }
    Pending takePending(Record& c) override {
        if (fault) return FAULT;
        if (!pending) return NOTHING;
        c = cmd; pending = false; return READY;
    }
    bool saveResult(uint8_t, const uint8_t* r, uint8_t n) override {
        if (!saveWorks) return false;
        result.assign(r, r + n); done = true; return true;
    }
    uint8_t findResult(uint8_t id, uint8_t* r, uint8_t& n, uint8_t& last) override {
        if (!have || id != cmd.id) return ERR_UNKNOWN_ID;
        if (!done) return ERR_BUSY;
        memcpy(r, result.data(), result.size()); n = (uint8_t)result.size();
        last = lastSegment(cmd.payloadLength); return ERR_NONE;
    }
    uint8_t lastMsgId() override { return have ? cmd.id : 0xFF; }
    uint16_t pendingRecords() override { return have && !done ? 1 : 0; }
    bool damaged() override { return fault; }
    Counters& counters() override { return wp4; }
};
