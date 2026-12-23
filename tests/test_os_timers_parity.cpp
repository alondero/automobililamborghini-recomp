// Timers: guest/os/timers.c against the original ROM words.
#include "mips_parity.h"
using namespace mips;

namespace {
constexpr uint32_t kRing = 0x8011eea0u, kLastCount = 0x8011eed0u, kTimers = 0x80300000u;
uint32_t timer(uint32_t i) { return kTimers + i * 0x40; }

// Mostly short waits, some equal, some past the 32-bit counter.
void set_time(Machine& m, uint32_t a, Random& random, bool zero) {
    const uint64_t high = random.chance(15) ? random.pick({1, 2, 0x7fffffffu, 0x80000000u, 0xffffffffu}) : 0;
    const uint32_t low = random.chance(40) ? 1000 * random.between(1, 4) : random.chance(50) ? random.below(100000) : random.next();
    const bool none = zero && random.chance(40);
    m.set_word(a, none ? 0 : static_cast<uint32_t>(high));
    m.set_word(a + 4, none ? 0 : low);
}
void ring(Machine& m, Random& random) {
    m.services[0x8007d4e0u] = [](Machine& at) { at.call("interrupts off", 0); at.result(at.random.below(2)); };
    m.services[0x8007d500u] = [](Machine& at) { at.call("interrupts back", 1); };
    m.services[0x80074ee0u] = [](Machine& at) { at.call("send message", 3); at.result(at.random.below(2) - 1); };
    m.services[0x80085920u] = [](Machine& at) {
        at.call("counter", 0);
        const uint32_t passed = at.random.chance(40) ? 1000 * at.random.below(5) : at.random.chance(60) ? at.random.below(200000) : at.random.next();
        at.result(at.word(kLastCount) + passed);
    };
    m.services[0x80086a80u] = [](Machine& at) { at.call("next interrupt", 1); };
    m.set_word(0x8008d5d0u, kRing);
    m.set_word(kLastCount, random.next());
    uint32_t last = kRing;
    const uint32_t count = random.below(6);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t at = timer(i);
        m.set_word(at + 4, last);
        m.set_word(last, at);
        set_time(m, at + 8, random, true);
        set_time(m, at + 0x10, random, true);
        m.set_word(at + 0x18, random.chance(30) ? 0 : 0x80310000u + 0x20 * random.below(4));
        m.set_word(at + 0x1c, random.next());
        last = at;
    }
    m.set_word(last, kRing);
    m.set_word(kRing + 4, last);
}
std::vector<uint32_t> set_timer(Machine& m, Random& random, unsigned) {
    ring(m, random);
    for (uint32_t o = 0; o < 0x20; o += 4) m.set_word(timer(7) + o, random.next());
    set_time(m, 0x80320000u, random, true);
    set_time(m, 0x80320008u, random, true);
    return {timer(7), random.next(), m.word(0x80320000u), m.word(0x80320004u), m.word(0x80320008u), m.word(0x8032000cu),
            random.next(), random.next()};
}
std::vector<uint32_t> interrupt(Machine& m, Random& random, unsigned) {
    ring(m, random);
    return {};
}
std::vector<uint32_t> next_interrupt(Machine& m, Random& random, unsigned) {
    ring(m, random);
    return {random.pick({0, 0, 1, 0xffffffffu}), random.next()};
}
std::vector<uint32_t> insert(Machine& m, Random& random, unsigned) {
    ring(m, random);
    set_time(m, timer(7) + 0x10, random, true);
    return {timer(7)};
}
}  // namespace

int main(int argc, char** argv) {
    const Suite suite(argc, argv);
    int failed = 0;
    failed |= suite.compare("osSetTimer", 4000, set_timer, {}, kInteger);
    // No unsigned number is below 0: the high word of the time that passed.
    failed |= suite.compare("func_8008619C", 6000, interrupt, {0x80085625u});
    failed |= suite.compare("func_80086314", 1000, next_interrupt);
    failed |= suite.compare("func_80086388", 6000, insert, {}, kPair);
    return failed;
}
