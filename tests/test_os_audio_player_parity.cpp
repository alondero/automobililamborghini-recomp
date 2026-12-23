// The two audio library calls the host replaces, against the ROM's own code.
#include "mips_parity.h"
using namespace mips;

constexpr uint32_t kMixer = 0x80300000u, kPlayers = 0x80300100u, kSetMask = 0x8007e4e0u;

static std::vector<uint32_t> setup(Machine& m, Random& random, unsigned) {
    for (uint32_t a = kMixer; a < kMixer + 0x200; a += 4) m.set_word(a, random.next());
    if (random.chance(20)) m.set_word(kMixer, 0);
    m.services[kSetMask] = [](Machine& at) {
        at.call("interrupt mask", 1);
        at.result(at.random.next());
    };
    return {kMixer, kPlayers + 0x20 * random.below(4)};
}

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int failed = 0;
    failed |= suite.compare("func_8007FFF0", 1000, setup);
    failed |= suite.compare("func_80079720", 1000, setup, {}, kInteger);
    return failed;
}
