// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// telemetry with only the modules below it. The positions are in ICD 3.3 and 3.4.
#include "../check.h"
#include "../stand_ins.h"
#include "../../../src/wp3_abhi/program/telemetry.h"

struct Board {
    FakeCan can; FakeStore store; Diagnostics diagnostics{store.wp4}; TcReceiver receiver{diagnostics};
    Telemetry telemetry{can, store, diagnostics, receiver};
    Board() { telemetry.begin(5000); }
    void at(uint32_t t) { telemetry.update(t); telemetry.checkPeer(); }
};

static void testHealth() {
    Board b;
    b.at(7999); CHECK(b.telemetry.health() == 0);
    b.at(8000); CHECK(b.telemetry.health() == 1 && b.diagnostics.lastError == 0x11);  // silent for 3 s
    b.diagnostics.lastError = 0;
    b.at(9000); CHECK(b.diagnostics.lastError == 0);                                  // reported once
    b.telemetry.onPeerHeartbeat(); CHECK(b.telemetry.health() == 0);
    b.at(11999); CHECK(b.telemetry.health() == 0); b.at(12000); CHECK(b.telemetry.health() == 1);
    b.telemetry.onPeerHeartbeat(); b.can.error = true; CHECK(b.telemetry.health() == 1);
    b.store.fault = true; CHECK(b.telemetry.health() == 2);                           // the worst one counts
}

static void testFlags() {
    Board b; CHECK(b.telemetry.flags() == 0x01);
    Replies r; r.count = 0; b.receiver.onFrame(frameOf(0x100, {1, 2, 1, 0, 4, 2, 0x63, 0x89}), 0, r);
    CHECK(b.telemetry.flags() == 0x03);
    b.can.error = true; b.store.wp4.resets = 1; CHECK(b.telemetry.flags() == 0x1B);
}

static void testReports() {
    Board b; b.telemetry.onPeerHeartbeat();
    b.telemetry.update(5000 + 120999);
    CHECK(same(b.telemetry.heartbeat(), 0x301, {0, 0xFF, 0, 120}));
    b.telemetry.update(5000 + 65535999UL); CHECK(b.telemetry.uptimeSeconds() == 65535);
    b.telemetry.update(5000 + 65536000UL); CHECK(b.telemetry.uptimeSeconds() == 0);
    b.store.wp4 = {0x01020304, 0x05060708, 0x090A0B0C, 0x0D0E0F10, 0x11121314};
    b.diagnostics.lastError = 0x0B; b.diagnostics.acceptedSegments = 7; b.diagnostics.crcErrors = 300;
    b.can.tec = 0xAA; b.can.rec = 0xBB; b.store.have = true;
    CHECK(same(b.telemetry.status(), 0x210, {0, 0x11, 0x0B, 7, 255, 255, 0xAA, 0xBB}));
    Bytes record(28, 0xEE); b.telemetry.housekeeping(record.data());
    CHECK((record == Bytes{2, 0, 0x0B, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
                           0, 1, 0xAA, 0xBB, 0xEE}));  // 27 bytes, and nothing after them
}

int main() {
    testHealth(); testFlags(); testReports();
    return report("Module telemetry");
}
