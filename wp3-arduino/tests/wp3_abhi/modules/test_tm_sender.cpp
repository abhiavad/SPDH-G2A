// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// tm_sender with only the modules below it.
#include "../check.h"
#include "../frames.h"
#include "../../../src/wp3_abhi/program/tm_sender.h"

static const uint8_t RESULT[4] = {0, 3, 0, 1};  // ICD 3.6, reference A

struct Sender {
    Counters wp4{}; Diagnostics diagnostics{wp4}; TmSender tx{diagnostics}; CanFrame frame{};
    Sender() { tx.start(4, 1, RESULT, 4); }
    bool poll(uint32_t t) { return tx.poll(t, frame); }
    bool sends(uint32_t t, uint16_t id, uint8_t seqOrVersion) { return poll(t) && frame.id == id && frame.data[id == 0x212 ? 0 : 1] == seqOrVersion; }
    void ack(uint8_t seq, uint8_t id = 1) { tx.onAck(frameOf(0x120, {id, seq, 0})); }
    void nack(uint8_t seq, uint8_t error) { tx.onNack(frameOf(0x121, {1, seq, error})); }
};

static void testOneFrameAtATime() {
    Sender s;
    CHECK(s.tx.active() && s.tx.sendingResult() && s.tx.msgId() == 1);
    CHECK(s.sends(0, 0x212, 1)); CHECK(!s.poll(1));
    s.ack(0); CHECK(!s.poll(2));           // wrong segment
    s.ack(0xFF, 9); CHECK(!s.poll(3));     // wrong message
    s.ack(0xFF); CHECK(s.sends(4, 0x213, 0));
    s.ack(0); CHECK(s.sends(5, 0x213, 1));
    s.ack(0xFE); CHECK(!s.tx.active());    // the final TM_ACK also confirms the last segment
    CHECK(s.wp4.resends == 0);
}

static void testSegmentTimeout() {
    Sender s; s.poll(0);
    CHECK(!s.poll(249)); CHECK(s.sends(250, 0x212, 1)); CHECK(s.wp4.resends == 1);
    CHECK(s.sends(500, 0x212, 1)); CHECK(s.sends(750, 0x212, 1)); CHECK(!s.poll(999) && s.tx.active());
    CHECK(!s.poll(1000) && !s.tx.active());  // after attempt 4, as in the example of ICD 3.1
    CHECK(s.diagnostics.lastError == 0x0B && s.wp4.resends == 3);
}

// Busy or full: wait 2 s. A second "busy" starts the 2 s again.
static void testBusy() {
    Sender s; s.poll(0); s.nack(0xFF, 0x07);
    CHECK(!s.poll(10)); CHECK(!s.poll(1900));
    s.nack(0xFF, 0x12); CHECK(!s.poll(1910)); CHECK(!s.poll(3909)); CHECK(s.sends(3910, 0x212, 1));
}

static void testStop() {
    Sender a; a.poll(0); a.nack(0xFF, 0x16); CHECK(!a.tx.active() && a.diagnostics.lastError == 0x16);
    Sender b; b.nack(0xFF, 0x16); CHECK(b.sends(0, 0x212, 1));  // nothing was sent yet: an old answer
    b.tx.abort(); CHECK(!b.tx.active() && !b.poll(5000));
    b.tx.start(5, 0xFF, RESULT, 0); CHECK(!b.tx.active());      // nothing to send
    b.tx.start(5, 0xFF, RESULT, 4); CHECK(b.tx.active() && !b.tx.sendingResult());  // housekeeping
}

// P-31: 4 attempts per frame and 4 per message. The STM32 accepts only the 4th try of each START and
// never confirms the message.
static void testAttemptsTogether() {
    Sender s; int starts = 0, tries = 0;
    for (uint32_t t = 0; t < 60000 && s.tx.active(); t++) {
        if (!s.poll(t)) continue;
        if (s.frame.id == 0x213) s.ack(s.frame.data[1]);
        else { starts++; if (++tries == 4) { s.ack(0xFF); tries = 0; } }
    }
    CHECK(starts == 16 && !s.tx.active());
}

int main() {
    testOneFrameAtATime(); testSegmentTimeout(); testBusy(); testStop(); testAttemptsTogether();
    return report("Module tm_sender");
}
