// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// can_frame alone. Expected bytes are copied from ICD v1.0, sections 3.3 to 3.6.
#include "../check.h"
#include "../frames.h"

static void testSegments() {
    CHECK(frameCount(1) == 1 && frameCount(3) == 1 && frameCount(4) == 2 && frameCount(100) == 34);
    CHECK(lastSegment(3) == 0 && lastSegment(100) == 33);
    CHECK(bytesInSegment(4, 0) == 3 && bytesInSegment(4, 1) == 1 && bytesInSegment(5, 1) == 2);
}

static void testBuild() {
    uint8_t two[2]; put16(two, 100); CHECK(two[0] == 0x00 && two[1] == 0x64);
    CHECK(same(makeReply(0x111, 1, 2, 3), 0x111, {1, 2, 3}));
    Bytes text; for (int i = 0; i < 100; i++) text.push_back((uint8_t)('0' + i % 10));
    CHECK(messageCrc(7, 3, text.data(), 100) == 0x5B61);
    CHECK(same(makeStart(0x100, 1, 3, 100, 0x5B61), 0x100, {1, 3, 1, 0, 0x64, 0x22, 0x5B, 0x61}));
    CHECK(same(makeData(0x101, 3, 0, text.data(), 100), 0x101, {3, 0, 3, 3, 0x13, 4, 0x13, 0x1A}));
    CHECK(same(makeData(0x101, 3, 33, text.data(), 100), 0x101, {3, 0x21, 0x13, 0x4F}));
}

static void testRead() {
    uint8_t b[3] = {0, 0, 0}; uint16_t corrected = 0;
    CHECK(readData(frameOf(0x101, {2, 1, 0x05, 0x50}), b, corrected) && b[0] == 'Z' && corrected == 0);
    // One wrong bit in two of the three codewords: both repaired, and both counted.
    CHECK(readData(frameOf(0x101, {2, 0, 0x14, 0x85, 0x13, 0x04, 0x06, 0x19}), b, corrected));
    CHECK(b[0] == 'A' && b[1] == '1' && b[2] == 'b' && corrected == 2);
    CHECK(!readData(frameOf(0x101, {2, 0, 0x14, 0x84, 0x13, 0x04, 0x06, 0x1B}), b, corrected));  // two in the last
}

// [ICD 3.3 "Data bytes (DLC)"]
static void testSizes() {
    int wrong = 0;
    for (uint8_t dlc = 0; dlc <= 8; dlc++) {
        CanFrame f = {0x102, dlc, {0}};  wrong += rightSize(f) != (dlc == 0);
        f.id = 0x103;                    wrong += rightSize(f) != (dlc == 1);
        f.id = 0x120;                    wrong += rightSize(f) != (dlc == 3);
        f.id = 0x121;                    wrong += rightSize(f) != (dlc == 3);
        f.id = 0x300;                    wrong += rightSize(f) != (dlc == 4);
        f.id = 0x100;                    wrong += !rightSize(f);  // tc_receiver answers
    }
    CHECK(wrong == 0);
}

int main() {
    testSegments(); testBuild(); testRead(); testSizes();
    return report("Module can_frame");
}
