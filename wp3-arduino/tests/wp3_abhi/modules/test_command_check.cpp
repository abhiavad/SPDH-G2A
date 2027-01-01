// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// command_check alone. The comparison with Simon is in test_command_executor.cpp.
#include "../check.h"
#include <vector>
#include "../../../src/wp3_abhi/program/command_check.h"

typedef std::vector<uint8_t> Bytes;

static void testCommandCheck() {
    auto c = [](uint8_t type, Bytes p) { return checkCommand(type, p.data(), (uint8_t)p.size()); };
    CHECK(c(1, {1}) == 0); CHECK(c(1, {2}) == 0); CHECK(c(1, {3, 0, 1}) == 0); CHECK(c(1, {4, 0}) == 0); CHECK(c(1, {5}) == 0);
    CHECK(c(1, {6}) == 0x06); CHECK(c(1, {0}) == 0x06);
    CHECK(c(1, {1, 0}) == 0x04); CHECK(c(1, {3, 0}) == 0x04);
    CHECK(c(1, {3, 1, 1}) == 0x15); CHECK(c(1, {3, 0, 2}) == 0x15); CHECK(c(1, {4, 1}) == 0x15);
    CHECK(c(7, {'A', 'z', '9'}) == 0); CHECK(c(7, {'A', ' '}) == 0x0A);
    CHECK(c(7, {}) == 0x04); CHECK(c(7, Bytes(100, 'x')) == 0); CHECK(c(7, Bytes(101, 'x')) == 0x04);
    // The characters just outside 0-9, A-Z and a-z.
    for (uint8_t wrong : {'/', ':', '@', '[', '`', '{', (char)0x80}) CHECK(c(7, {wrong}) == 0x0A);
}

int main() {
    testCommandCheck();
    return report("Module command_check");
}
