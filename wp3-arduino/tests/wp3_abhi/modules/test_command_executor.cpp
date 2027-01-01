// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// command_executor with only the modules below it, compared with Simon's results.
#include "../check.h"
#include "../stand_ins.h"
#include "../../../src/wp3_abhi/program/command_check.h"
#include "../../../src/wp3_abhi/program/command_executor.h"
#include "simon_reference.h"  // made by check_with_simon.py

// Every answer and every result must be what Simon's simulated boards give:
// check_command() and carry_out() in his fake_STM32.py. The commands come in the same order.
static void testAgainstSimon() {
    FakeCan can; FakeStore store; FakeOutput out;
    Diagnostics diagnostics(store.counters()); TcReceiver receiver(diagnostics);
    Telemetry telemetry(can, store, diagnostics, receiver);
    CommandExecutor executor(out, store, diagnostics, telemetry);
    telemetry.begin(0); executor.begin();
    int otherAnswer = 0, otherResult = 0, executed = 0;
    for (const SimonCommand& s : SIMON_COMMANDS) {
        if (checkCommand(s.type, s.payload, s.length) != s.error) otherAnswer++;
        if (s.error != 0) continue;
        Record command{};
        command.type = s.type; command.payloadLength = s.length;
        memcpy(command.payload, s.payload, s.length);
        uint8_t result[icd::MAX_RESULT];
        const uint8_t n = executor.execute(command, result);
        if (n != s.resultLength || memcmp(result, s.result, n) != 0) otherResult++;
        executed++;
    }
    CHECK(otherAnswer == 0); CHECK(otherResult == 0); CHECK(executed > 60);
}

struct Executor {
    FakeCan can; FakeStore store; FakeOutput out; Diagnostics diagnostics{store.wp4};
    TcReceiver receiver{diagnostics}; Telemetry telemetry{can, store, diagnostics, receiver};
    CommandExecutor executor{out, store, diagnostics, telemetry};
    Bytes run(Bytes p) {
        Record c{}; c.type = 1; c.payloadLength = (uint8_t)p.size(); memcpy(c.payload, p.data(), p.size());
        Bytes r(icd::MAX_RESULT); r.resize(executor.execute(c, r.data())); return r;
    }
};

static void testAlone() {
    Executor e; e.executor.begin(); CHECK(e.out.state == 0 && e.out.calls == 1);
    CHECK((e.run({6}) == Bytes{1, 6, 6}));       // the safeguard behind checkCommand()
    e.store.wp4 = {0x01020304, 0x05060708, 0x090A0B0C, 0x0D0E0F10, 0x11121314};
    CHECK((e.run({5}) == Bytes{0, 5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20}));
    Executor f; f.out.works = false; f.executor.begin(); CHECK(f.diagnostics.lastError == 0x08);
}

int main() {
    testAgainstSimon(); testAlone();
    return report("Module command_executor");
}
