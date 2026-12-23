// USA Rumble Pak motor source against the ROM. The port runs its host versions
// of these functions; this proves the reference source only.
#include "mips_parity.h"
using namespace mips;

constexpr uint32_t kPresent = 0x80110f08u, kRunning = 0x80110f18u, kStrength = 0x80110f28u, kPulse = 0x80110f38u;

static std::vector<uint32_t> motors(Machine& m, Random& random, unsigned) {
    m.services[0x800740c0u] = [](Machine& s) { s.call("event", 3); };
    // The driver's result varies. 4 means that it could not reach the pack.
    const auto driver = [](const char* name, int count) {
        return [=](Machine& s) {
            s.call(name, count);
            s.result(s.random.chance(33) ? 4 : s.random.below(12));
        };
    };
    m.services[0x8007a078u] = driver("motor on", 1);
    m.services[0x80079f10u] = driver("motor off", 1);
    m.services[0x8007a360u] = driver("open", 3);
    m.set_word(0x80112670u, random.next());
    m.set_word(0x80110d60u, random.next());
    for (uint32_t i = 0; i < 0x1a0; i += 4) m.set_word(0x80110d68u + i, random.next());
    for (uint32_t port = 0; port < 4; ++port) {
        m.set_word(kPresent + port * 4, random.chance(80) ? random.chance(80) ? 1 : random.next() : 0);
        m.set_word(kRunning + port * 4, random.chance(50));
        m.set_word(kStrength + port * 4, random.chance(50)
            ? random.pick({0, 1, 5, 6, 7, 69, 70, 71, 72, 80, 81, 0xffffffffu}) : random.below(91));
        m.set_word(kPulse + port * 4, random.chance(30)
            ? random.pick({0, 255, 256, 257, 511, 1500, 0xffffffffu}) : random.below(521));
    }
    return {random.below(4), random.chance(40) ? random.below(91)
        : random.pick({0, 5, 79, 80, 81, 0x08000000u, 0x08000010u, 0x7fffffffu, 0xffffffffu})};
}

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int failed = 0;
    failed |= suite.compare("func_8006A7A0", 1000, motors);
    failed |= suite.compare("func_8006A82C", 1000, motors);
    // The limit of 80 comes first, so bit 27 is never set.
    failed |= suite.compare("func_8006A8B4", 2000, motors, {0x80069ce4u});
    failed |= suite.compare("func_8006A910", 4000, motors);
    return failed;
}
