// Video output: guest/os/video.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

constexpr uint32_t kStates = 0x8008d140u, kShown = 0x8008d1a0u, kNext = 0x8008d1a4u, kMode = 0x80300000u;

static std::vector<uint32_t> frame(Machine& m, Random& random, unsigned) {
    m.services[0x8007d4e0u] = [](Machine& at) { at.call("interrupts off", 0); at.result(at.random.below(2)); };
    m.services[0x8007d500u] = [](Machine& at) { at.call("interrupts back", 1); };
    m.services[0x80078d50u] = [](Machine& at) { at.call("physical address", 1); at.result(at.random.next() & 0x00ffffff); };
    m.services[0x8007d440u] = [](Machine& at) {
        at.call("clear", 2);
        for (uint32_t i = 0; i < at.arg(1); ++i) at.set_byte(at.arg(0) + i, 0);
    };
    m.device = [](Machine& at, uint32_t address) {
        if (address != 0xa4400010u) return at.random.next();
        return at.random.chance(50) ? at.random.below(14) : at.random.below(525);
    };
    for (uint32_t i = 0; i < 0x60; i += 4) m.set_word(kStates + i, random.next());
    for (uint32_t i = 0; i < 0x50; i += 4) m.set_word(kMode + i, random.next());
    const bool swapped = random.chance(50);
    m.set_word(kShown, kStates + (swapped ? 0x30 : 0));
    m.set_word(kNext, kStates + (swapped ? 0 : 0x30));
    const float factors[] = {1.0f, 0.5f, 0.833f, 0.0f, 1.7f, 3.0f, -0.25f, 1e-3f, 6e5f, 1.5e6f, 1e30f};
    for (uint32_t state : {kStates, kStates + 0x30}) {
        m.set_word(state + 8, random.chance(50) ? kMode : 0x8008d4e0u + 0x50 * random.below(3));
        m.set_word(state + 0x24, std::bit_cast<uint32_t>(random.chance(70) ? factors[random.below(11)]
                                                                          : static_cast<float>(random.below(100000)) / 30000.0f));
    }
    m.set_word(0x80000300u, random.below(4));
    return {random.next(), random.next(), random.next()};
}

// The first tests the sign of a 12-bit number. The others need a conversion that
// does not fit a word, and the interpreter sets no such flag.
static const std::set<uint32_t> kUnreachable = {0x800850dc};

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int bad = suite.compare("__osViInit", 1000, frame);
    bad |= suite.compare("osViSetEvent", 300, frame);
    bad |= suite.compare("func_80085C10", 5000, frame, kUnreachable);
    return bad;
}
