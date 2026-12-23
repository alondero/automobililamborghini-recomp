// Parity of the contact step's vector helpers against their generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

#define VECTOR_BODIES(X) \
    X(80063DF8) X(80063E68) X(80063ED8) X(80063F3C) X(8006406C) X(80064104) \
    X(80064128) X(80064150) X(80064184) X(8006424C) X(80064DE0)
#define DECLARE(name) PARITY_BODY(func_##name);
VECTOR_BODIES(DECLARE)

extern "C" void func_80064F64(uint8_t* rdram, recomp_context* ctx) { math("absolute", rdram, ctx, std::fabs); }

constexpr uint32_t kResult = 0x80300000u, kFirst = 0x80300100u, kSecond = 0x80300200u;

// Ordinary sizes, sizes around the 0.01 limits, both zeros and large values.
static uint32_t value(Random& random) {
    switch (random.below(10)) {
    case 0: return bits(0.0f);
    case 1: return bits(-0.0f);
    case 2: return bits(random.range(-0.02f, 0.02f));
    case 3: return bits(random.pick({0, 1}) ? 0.01f : -0.01f);
    case 4: return bits(random.range(-1.0f, 1.0f));
    case 5: return bits(random.range(-1.0e9f, 1.0e9f));
    default: return bits(random.range(-6000.0f, 6000.0f));
    }
}
static void vectors(uint8_t* rdram, Random& random, unsigned index) {
    const float scale = index % 3 == 0 ? 1.0e-4f : 1.0f;
    for (uint32_t base : {kResult, kFirst, kSecond}) {
        for (uint32_t i = 0; i < 12; ++i) {
            uint32_t v = value(random);
            float f;
            std::memcpy(&f, &v, 4);
            floating(rdram, base + i * 4, f * scale);
        }
    }
}
static uint32_t at(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }

// Result pointer, then two vectors by value.
static std::vector<uint32_t> two_values(uint8_t* rdram, Random& random, unsigned index) {
    vectors(rdram, random, index);
    std::vector<uint32_t> a{kResult};
    for (uint32_t v : {kFirst, kSecond}) for (uint32_t i = 0; i < 3; ++i) a.push_back(at(rdram, v + i * 4));
    return a;
}
static std::vector<uint32_t> two_values_only(uint8_t* rdram, Random& random, unsigned index) {
    auto a = two_values(rdram, random, index);
    a.erase(a.begin());
    return a;
}
static std::vector<uint32_t> two_pointers(uint8_t* rdram, Random& random, unsigned index) {
    vectors(rdram, random, index);
    // The result may be one of the inputs.
    return {random.chance(20) ? kFirst : random.chance(20) ? kSecond : kResult, kFirst, kSecond};
}
static std::vector<uint32_t> build(uint8_t* rdram, Random& random, unsigned index) {
    vectors(rdram, random, index);
    float_arguments = {get_float(rdram, kFirst), get_float(rdram, kFirst + 4)};
    return {0, 0, at(rdram, kFirst + 8), kResult};
}
static std::vector<uint32_t> value_to_pointer(uint8_t* rdram, Random& random, unsigned index) {
    vectors(rdram, random, index);
    return {at(rdram, kFirst), at(rdram, kFirst + 4), at(rdram, kFirst + 8), kResult};
}
static std::vector<uint32_t> first_and_second(uint8_t* rdram, Random& random, unsigned index) {
    vectors(rdram, random, index);
    return {kFirst, kSecond};
}
static std::vector<uint32_t> corners(uint8_t* rdram, Random& random, unsigned index) {
    vectors(rdram, random, index);
    return {kFirst, at(rdram, kSecond), at(rdram, kSecond + 4), at(rdram, kSecond + 8)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80063DF8, base, 3000, two_values, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80063E68, base, 3000, two_values, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80063ED8, base, 3000, two_pointers, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80063F3C, base, 6000, two_values, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8006406C, base, 6000, two_values_only, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80064104, base, 3000, build, {});
    failed |= COMPARE_BODY(func_80064128, base, 3000, first_and_second, {});
    failed |= COMPARE_BODY(func_80064150, base, 3000, value_to_pointer, {});
    failed |= COMPARE_BODY(func_80064184, base, 6000, first_and_second, {});
    failed |= COMPARE_BODY(func_8006424C, base, 6000, value_to_pointer, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80064DE0, base, 4000, corners, {}, 1, kFloat);
    return failed;
}
