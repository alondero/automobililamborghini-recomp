// USA 64-bit integer helper parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8007DD80);
PARITY_BODY(func_8007DDAC);
PARITY_BODY(func_8007DDE8);
PARITY_BODY(func_8007DE24);
PARITY_BODY(func_8007DE50);
PARITY_BODY(func_8007DE8C);
PARITY_BODY(func_8007DEE8);
PARITY_BODY(func_8007DF18);
PARITY_BODY(func_8007DF78);
PARITY_BODY(func_8007E014);

extern "C" void do_break(uint32_t vram) {
    std::cerr << "division trap at " << std::hex << vram << '\n';
    std::abort();
}

// Any size and sign, and the ends of both words.
static uint64_t number(Random& random) {
    static const uint64_t ends[] = {0, 1, 2, 0x7fffffffull, 0x80000000ull, 0xffffffffull, 0x100000000ull,
                                    0x7fffffffffffffffull, 0x8000000000000000ull, 0xffffffffffffffffull};
    if (random.chance(20)) return random.pick(ends);
    uint64_t value = static_cast<uint64_t>(random.next()) << 32;
    value = (value | random.next()) >> random.below(64);
    return random.chance(30) ? 0 - value : value;
}
static std::vector<uint32_t> pair(uint64_t a, uint64_t b) {
    return {static_cast<uint32_t>(a >> 32), static_cast<uint32_t>(a), static_cast<uint32_t>(b >> 32), static_cast<uint32_t>(b)};
}
static std::vector<uint32_t> two(uint8_t*, Random& random, unsigned) {
    const uint64_t a = number(random);
    return pair(a, number(random));
}
static std::vector<uint32_t> shift(uint8_t*, Random& random, unsigned index) {
    return pair(number(random), random.chance(80) ? index % 64 : number(random));
}
// The original traps on a zero divisor and on the quotient 2^63.
static std::vector<uint32_t> division(uint8_t*, Random& random, unsigned) {
    uint64_t a = number(random), b = number(random);
    if (b == 0) b = 7;
    if (a == 0x8000000000000000ull && b == ~0ull) a = 5;
    if (random.chance(10)) a = b * random.below(9);
    return pair(a, b);
}
static std::vector<uint32_t> short_division(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 0x20; i += 4) word(rdram, 0x80300000u + i, random.next());
    const uint64_t a = number(random);
    uint32_t divisor = static_cast<uint32_t>(random.between(-300, 300));
    if (random.chance(30)) divisor = random.next();
    if ((divisor & 0xffff) == 0) divisor += 1;
    return {0x80300000u, 0x80300010u, static_cast<uint32_t>(a >> 32), static_cast<uint32_t>(a), divisor};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_8007DD80, base, 6000, shift, {}, 1, kPair);
    failed |= COMPARE_BODY(func_8007DE24, base, 6000, shift, {}, 1, kPair);
    failed |= COMPARE_BODY(func_8007E014, base, 6000, shift, {}, 1, kPair);
    failed |= COMPARE_BODY(func_8007DEE8, base, 6000, two, {}, 1, kPair);
    // The listed outcomes are the two division traps.
    failed |= COMPARE_BODY(func_8007DDAC, base, 10000, division, {0x8007d1c8u}, 1, kPair);
    failed |= COMPARE_BODY(func_8007DE50, base, 10000, division, {0x8007d26cu}, 1, kPair);
    failed |= COMPARE_BODY(func_8007DDE8, base, 10000, division, {0x8007d204u}, 1, kPair);
    failed |= COMPARE_BODY(func_8007DE8C, base, 10000, division, {0x8007d2acu, 0x8007d2c8u}, 1, kPair);
    failed |= COMPARE_BODY(func_8007DF78, base, 10000, division, {0x8007d39cu, 0x8007d3b8u}, 1, kPair);
    failed |= COMPARE_BODY(func_8007DF18, base, 6000, short_division, {0x8007d334u, 0x8007d35cu});
    return failed;
}
