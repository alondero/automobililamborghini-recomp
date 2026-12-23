// Parity of the contact step's scalar helpers against their generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

#define ANGLE_BODIES(X) \
    X(80064EEC) X(80064F64) X(80064FA8) X(800651BC) X(800652D0) X(80065344) \
    X(800653C0) X(80065408) X(8006550C) X(800655FC) X(80065678)
#define DECLARE(name) PARITY_BODY(func_##name);
ANGLE_BODIES(DECLARE)

extern "C" {
void func_80075730(uint8_t* rdram, recomp_context* ctx) { math("sine", rdram, ctx, std::sin); }
void func_800758F0(uint8_t* rdram, recomp_context* ctx) { math("cosine", rdram, ctx, std::cos); }
}

static float any(Random& random) {
    static constexpr float edges[] = {0.0f, -0.0f, 0.001f, -0.001f, 0.0316f, 0.333819f, -0.333819f, 1.061174f,
                                      -1.061174f, 1.0f, -1.0f, 2.0f, 2.5f, 3.1415927f, 1.5707964f, 1.0e-20f};
    switch (random.below(6)) {
    case 0: return random.pick(edges);
    case 1: return random.range(-0.05f, 0.05f);
    case 2: return random.range(-1.5f, 1.5f);
    case 3: return random.range(-1.0e6f, 1.0e6f);
    default: return random.range(-200.0f, 200.0f);
    }
}
static std::vector<uint32_t> two_floats(uint8_t*, Random& random, unsigned) {
    float_arguments = {any(random), any(random)};
    return {};
}
// A count divided by a small whole step, as in the only call, and other values.
static std::vector<uint32_t> division(uint8_t*, Random& random, unsigned index) {
    if (index % 2) float_arguments = {static_cast<float>(random.below(20)), static_cast<float>(random.between(1, 4))};
    else float_arguments = {random.range(-10.0f, 5000.0f), random.range(0.5f, 60.0f)};
    return {};
}
static std::vector<uint32_t> direction(uint8_t*, Random& random, unsigned index) {
    if (index % 3 == 0) {
        const float turn = random.range(-3.2f, 3.2f), length = random.pick({0, 1}) ? 60.0f : 1.0f;
        float_arguments = {std::sin(turn) * length, std::cos(turn) * length};
    } else {
        float_arguments = {any(random), any(random)};
    }
    return {};
}
static std::vector<uint32_t> ratio(uint8_t*, Random& random, unsigned) {
    float_arguments = {random.chance(20) ? any(random) : random.range(-1.0f, 1.0f), 0.0f};
    return {};
}
static std::vector<uint32_t> number(uint8_t*, Random& random, unsigned index) {
    return {static_cast<uint32_t>(index < 64 ? static_cast<int>(index) - 8 : random.between(-100, 60))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80064EEC, base, 5000, division, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80064F64, base, 3000, two_floats, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80064FA8, base, 20000, direction, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_800651BC, base, 8000, ratio, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_800652D0, base, 8000, two_floats, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80065344, base, 8000, two_floats, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_800653C0, base, 3000, two_floats, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80065408, base, 8000, ratio, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_8006550C, base, 8000, ratio, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_800655FC, base, 500, number, {}, 1, kFloat);
    failed |= COMPARE_BODY(func_80065678, base, 5000, two_floats, {}, 1, kFloat);
    return failed;
}
