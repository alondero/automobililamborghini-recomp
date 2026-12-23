// Audio output: guest/os/audio_device.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

static void machine(Machine& m, Random& random) {
    m.device = [](Machine& at, uint32_t address) {
        const uint32_t value = at.random.next();
        return address == 0xa450000cu ? (value & 0x7fffffffu) | (at.random.chance(35) ? 0x80000000u : 0) : value;
    };
    m.services[0x80078d50u] = [](Machine& at) { at.call("physical address", 1); at.result(at.random.next()); };
    m.set_word(0x8008d088, random.pick({48681812, 48681812, 49656530, 48628316}));
    m.set_byte(0x8008d100, random.pick({0, 0, 1, 1, 0x80}));
}
static std::vector<uint32_t> frequency(Machine& m, Random& random, unsigned) {
    machine(m, random);
    // The clock is a positive constant. Other values only reach the odd corners.
    if (random.chance(10)) m.set_word(0x8008d088, random.next() | 0x80000000u);
    if (random.chance(2)) {
        m.set_word(0x8008d088, 0x7fffffffu);
        return {1};
    }
    const uint32_t clock = m.word(0x8008d088);
    switch (random.below(6)) {
    case 0: return {static_cast<uint32_t>(random.between(4000, 48000))};
    case 1: return {(clock & 0x7fffffff) / static_cast<uint32_t>(random.between(125, 140)) + random.below(3)};
    case 2: return {(clock & 0x7fffffff) / (66 * static_cast<uint32_t>(random.between(1, 18)) + random.below(3)) + random.below(3)};
    case 3: return {1 + random.below(64)};
    case 4: return {0x7ffffff0u + random.below(32)};
    default: return {random.chance(20) ? 0 : random.next()};
    }
}
static std::vector<uint32_t> buffer(Machine& m, Random& random, unsigned) {
    machine(m, random);
    const uint32_t start = 0x80200000u + 8 * random.below(0x8000);
    return {start, random.chance(50) ? (0x2000u - start) & 0x3fff : 8 * random.below(0x800)};
}

// The last two are the original's division checks: the period is at least 132, and
// the most negative clock with a period of -1 would trap. The first three need a
// conversion that does not fit a word, and the interpreter sets no such flag.
static const std::set<uint32_t> kFrequencyUnreachable = {0x80078c64, 0x80078c7c};

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int bad = suite.compare("osAiSetFrequency", 6000, frequency, kFrequencyUnreachable, kInteger);
    bad |= suite.compare("osAiSetNextBuffer", 1500, buffer, {}, kInteger);
    bad |= suite.compare("osAiGetLength", 50, buffer, {}, kInteger);
    bad |= suite.compare("func_80080950", 300, buffer, {}, kInteger);
    return bad;
}
