// USA float math parity against the generated ROM oracles.
#include "race_core_parity.h"
#include <limits>
using namespace parity;

PARITY_BODY(func_80075720);
PARITY_BODY(func_80075730);
PARITY_BODY(func_800758F0);
PARITY_BODY(func_80075C30);
PARITY_BODY(func_8007FC20);

static float from_bits(uint32_t b) {
    float v;
    std::memcpy(&v, &b, 4);
    return v;
}
// Every sign, exponent and special value, multiples of a quarter turn, the
// limits between the ranges, and everyday angles.
static float angle(Random& random, unsigned index) {
    static const uint32_t special[] = {
        0x00000000u, 0x00000001u, 0x007fffffu, 0x00800000u, 0x397fffffu, 0x39800000u, 0x3fbfffffu, 0x3fc00000u,
        0x3fc90fdbu, 0x40490fdbu, 0x40c90fdbu, 0x4d7fffffu, 0x4d800000u, 0x7f7fffffu, 0x7f800000u, 0x7f800001u,
        0x7fbfffffu, 0x7fc00000u, 0x7fffffffu,
    };
    constexpr unsigned count = sizeof special / sizeof *special;
    if (index < 2 * count) return from_bits(special[index / 2] | (index & 1 ? 0x80000000u : 0));
    switch (index % 4) {
    case 0: return from_bits(random.next());
    case 1: return static_cast<float>(random.between(-400, 400)) * 1.5707964f + from_bits(random.next() & 0xbfffffffu) * 1e-9f;
    case 2: return random.range(-12.0f, 12.0f);
    default: return from_bits((random.next() & 0x807fffffu) | static_cast<uint32_t>(random.between(0x70, 0x9c)) << 23);
    }
}
static std::vector<uint32_t> one_float(uint8_t*, Random& random, unsigned index) {
    float_arguments = {angle(random, index), 0.0f};
    return {};
}
// The recompiler rejects a square root of NaN, and no caller passes one.
static std::vector<uint32_t> square(uint8_t* rdram, Random& random, unsigned index) {
    one_float(rdram, random, index);
    if (std::isnan(float_arguments[0])) float_arguments[0] = random.range(0.0f, 1e6f);
    return {};
}
static std::vector<uint32_t> seed(uint8_t* rdram, Random& random, unsigned index) {
    word(rdram, 0x8008d0e0u, index < 4 ? 0x3fffffffu + index : random.next());
    return {};
}
static std::vector<uint32_t> vector(uint8_t* rdram, Random& random, unsigned index) {
    for (uint32_t i = 0; i < 3; ++i) {
        const bool zero = index < 8 && !(index >> i & 1);
        floating(rdram, 0x80300000u + i * 0x40, zero ? 0.0f : random.range(-300.0f, 300.0f) * (random.chance(20) ? 1e-22f : 1.0f));
    }
    return {0x80300000u, 0x80300040u, 0x80300080u};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80075720, base, 20000, square, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80075730, base, 60000, one_float, {}, 1, kFloat);
    // The angle is made positive first, so its rounding never takes the negative side.
    failed |= COMPARE_BODY(func_800758F0, base, 60000, one_float, {0x80074d65u}, 1, kFloat);
    failed |= COMPARE_BODY(func_80075C30, base, 1000, seed, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8007FC20, base, 2000, vector, {});
    return failed;
}
