// USA video setting and clock parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80073DD0);
PARITY_BODY(func_80075C60);
PARITY_BODY(func_80082F90);

static constexpr uint32_t kNext = 0x8008d1a4u, kStates = 0x8008d140u, kModes = 0x80300000u, kClock = 0x8011eec0u;

// The shared digest does not cover this state, so each call records it.
static void service(const char* name, uint8_t* rdram, std::vector<uint32_t> values) {
    for (uint32_t i = 0; i < 24; ++i) values.push_back(static_cast<uint32_t>(get_word(rdram, kStates + 4 * i)));
    record(name, rdram, values);
}
extern "C" {
void func_8007E0E0(uint8_t* rdram, recomp_context* ctx) {
    service("interrupts off", rdram, {});
    ctx->r2 = address(static_cast<uint32_t>(get_word(rdram, kModes - 4)));
}
// The video thread can run again, so the clock moves on.
void func_8007E100(uint8_t* rdram, recomp_context* ctx) {
    service("interrupts back", rdram, {low(ctx->r4)});
    for (uint32_t i = 0; i < 3; ++i) word(rdram, kClock + 4 * i, reply(0xffffffffu) + i);
}
void func_80086520(uint8_t* rdram, recomp_context* ctx) {
    service("counter", rdram, {});
    ctx->r2 = address(static_cast<uint32_t>(get_word(rdram, kModes - 8)));
}
}

static void state(uint8_t* rdram, Random& random) {
    for (uint32_t i = 0; i < 24; ++i) word(rdram, kStates + 4 * i, random.next());
    word(rdram, kNext, kStates + 0x30 * random.below(2));
    word(rdram, kModes - 4, random.chance(80) ? random.below(2) : random.next());
}
static std::vector<uint32_t> black(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {random.chance(40) ? random.next() & 0xffffff00u : random.chance(50) ? random.below(3) : random.next()};
}
static std::vector<uint32_t> mode(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    for (uint32_t i = 0; i < 80; ++i) word(rdram, kModes + 4 * i, random.next());
    return {kModes + 0x50 * random.below(3)};
}
static std::vector<uint32_t> read_clock(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    const uint32_t last = random.next();
    word(rdram, kClock, random.chance(50) ? random.below(10) : random.next());
    word(rdram, kClock + 4, random.chance(50) ? 0xffffffffu - random.below(1000000) : random.next());
    word(rdram, kClock + 8, last);
    word(rdram, kModes - 8, random.chance(60) ? last + random.below(2000000) : random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80073DD0, base, 2000, black, {});
    failed |= COMPARE_BODY(func_80075C60, base, 1000, mode, {});
    failed |= COMPARE_BODY(func_80082F90, base, 4000, read_clock, {}, 1, kPair);
    return failed;
}
