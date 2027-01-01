// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// send_queue with only the modules below it.
#include "../check.h"
#include "../stand_ins.h"
#include "../../../src/wp3_abhi/program/send_queue.h"

// A chip that takes only `room` frames.
struct SmallCan : FakeCan {
    int room = 0;
    bool send(const CanFrame& f) override { return room > 0 && room-- && FakeCan::send(f); }
};
static CanFrame number(uint8_t n) { return frameOf(0x110, {n, 0, 0}); }

static void testOrderAndRoom() {
    SmallCan can; SendQueue q(can); q.begin(0);
    CHECK(q.empty() && q.space() == 8);
    for (uint8_t i = 0; i < 9; i++) q.add(number(i));  // the 9th does not fit
    CHECK(q.space() == 0);
    can.room = 3; q.flush(1); CHECK(can.tx.size() == 3 && q.space() == 3);
    q.add(number(20));
    can.room = 99; q.flush(2); CHECK(q.empty() && can.tx.size() == 9);
    bool order = true; for (uint8_t i = 0; i < 8; i++) order = order && can.tx[i].data[0] == i;
    CHECK(order && can.tx[8].data[0] == 20);
}

// P-14
static void testBlocked() {
    SmallCan can; SendQueue q(can); q.begin(0);
    q.flush(1000); q.add(number(1));             // the 250 ms do not count while nothing waits
    q.flush(1249); CHECK(!q.empty());
    q.flush(1250); CHECK(q.empty() && can.tx.empty());
    q.add(number(2)); q.add(number(3)); can.room = 1;
    q.flush(1400); q.flush(1649); CHECK(!q.empty());  // one frame got through: 250 ms from there
    q.flush(1650); CHECK(q.empty() && can.tx.size() == 1);
}

int main() {
    testOrderAndRoom(); testBlocked();
    return report("Module send_queue");
}
