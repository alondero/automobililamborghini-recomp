// The serial chip's memory: guest/os/serial_registers.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

static std::vector<uint32_t> access(Machine& m, Random& random, unsigned) {
    m.device = [](Machine& at, uint32_t address) {
        if (address != 0xa4800018u) return at.random.next();
        return (at.random.next() & ~3u) | (at.random.chance(60) ? 0 : at.random.below(4));
    };
    m.set_word(0x80300000u, random.next());
    return {0x1fc007c0u + 4 * random.below(16), random.chance(50) ? 0x80300000u : 0x80300010u};
}

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int bad = suite.compare("func_8007D290", 500, access, {}, kInteger);
    bad |= suite.compare("func_8007D2E0", 500, access, {}, kInteger);
    bad |= suite.compare("func_80085260", 500, access, {}, kInteger);
    return bad;
}
