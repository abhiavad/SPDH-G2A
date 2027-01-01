// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// fault_hook with only the modules below it.
#include "../check.h"
#include "../frames.h"
#include "../../../src/wp3_abhi/program/fault_hook.h"

static const CanFrame START_A = frameOf(0x100, {1, 1, 3, 0, 3, 1, 0xDE, 0xA2});
static const CanFrame DATA_A = frameOf(0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 0x07});
static const CanFrame DATA_1 = frameOf(0x101, {1, 1, 0x10, 0x07});

// The received frame after the fault.
static CanFrame after(FaultHook& hook, CanFrame f) { CHECK(hook.onReceive(f)); return f; }

static void testReceive() {
    FaultHook hook;
    CHECK(same(after(hook, DATA_A), 0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 0x07}));  // no fault chosen
    CHECK(!hook.armByDigit('0') && !hook.armByDigit('7'));
    CHECK(hook.armByDigit('1'));
    CHECK(same(after(hook, DATA_1), 0x101, {1, 1, 0x10, 0x07}));                 // only segment 0
    CHECK(same(after(hook, DATA_A), 0x101, {1, 0, 0, 0x1F, 0, 0, 0x10, 0x07}));
    CHECK(same(after(hook, DATA_A), 0x101, {1, 0, 0, 0x1E, 0, 0, 0x10, 0x07}));  // only once
    hook.armByDigit('2'); CHECK(same(after(hook, DATA_A), 0x101, {1, 0, 0, 0x1D, 0, 0, 0x10, 0x07}));
    hook.armByDigit('3'); CHECK(same(after(hook, START_A), 0x100, {1, 1, 3, 0, 3, 1, 0xDE, 0xA3}));
    CanFrame f = DATA_A;
    hook.armByDigit('4'); CHECK(!hook.onReceive(f)); CHECK(hook.onReceive(f));
    hook.arm(FAULT_FLIP_BITS, 1, 1, 0x0100, 1);  // the second codeword, which DATA_1 does not have
    CHECK(same(after(hook, DATA_1), 0x101, {1, 1, 0x10, 0x07}));
    hook.arm(FAULT_LOSE_SEGMENT, 0, 0, 0, 2); CHECK(!hook.onReceive(f) && !hook.onReceive(f) && hook.onReceive(f));
}

static void testSend() {
    FaultHook hook; const CanFrame ack = makeReply(0x110, 1, 0, 0), stored = makeReply(0x113, 1, 0, 0);
    hook.armByDigit('5');
    CHECK(hook.onSend(makeReply(0x110, 1, 0xFF, 0)) && hook.onSend(stored));
    CHECK(!hook.onSend(ack)); CHECK(hook.onSend(ack));
    hook.armByDigit('6'); CHECK(hook.onSend(ack) && !hook.onSend(stored)); CHECK(hook.onSend(stored));
}

int main() {
    testReceive(); testSend();
    return report("Module fault_hook");
}
