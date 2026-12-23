// USA matrix builder parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define MATRICES(X) X(80073A34) X(80075190) X(800751E4) X(80075230) X(80075278) X(800752D0) X(80075500) X(80075560) \
    X(800756B4) X(80075E90) X(80076024) X(80076080) X(80076338) X(800763B0) X(800767F0) X(8007F830) X(8007F930) \
    X(8007F9B8) X(8007F9E8)
#define DECLARE(name) PARITY_BODY(func_##name);
MATRICES(DECLARE)

extern "C" {
void func_80075720(uint8_t* rdram, recomp_context* ctx) { math("square root", rdram, ctx, std::sqrt); }
void func_80075730(uint8_t* rdram, recomp_context* ctx) { math("sine", rdram, ctx, std::sin); }
void func_800758F0(uint8_t* rdram, recomp_context* ctx) { math("cosine", rdram, ctx, std::cos); }
// The vector lies on the stack, so the call is known by its values. The result
// varies and need not have length 1.
void func_8007FC20(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t parts[] = {low(ctx->r4), low(ctx->r5), low(ctx->r6)};
    std::vector<uint32_t> values{static_cast<uint32_t>(get_word(rdram, 0x8011c630u))};
    for (uint32_t part : parts) values.push_back(static_cast<uint32_t>(get_word(rdram, part)));
    record("unit vector", rdram, values);
    for (uint32_t part : parts) floating(rdram, part, get_float(rdram, part) * 0.01f + static_cast<float>(reply(100)) * 0.001f);
}
}

constexpr uint32_t kOut = 0x80300000u, kIn = 0x80310000u, kExtra = 0x80320000u;

static uint32_t number(Random& random, float limit) {
    if (random.chance(10)) return bits(static_cast<float>(random.pick({-1, 0, 1, 2, 100})));
    return bits(random.range(-limit, limit));
}
static void dirty(uint8_t* rdram, Random& random) {
    for (uint32_t i = 0; i < 0x200; i += 4) word(rdram, kOut + i, random.next());
    for (uint32_t i = 0; i < 0x40; i += 4) word(rdram, kExtra + i, random.next());
    word(rdram, 0x8011c630u, random.next());
}

static std::vector<uint32_t> three(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    return {kOut, number(random, 30000.0f), number(random, 30000.0f), number(random, 30000.0f)};
}
static std::vector<uint32_t> turn(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    return {kOut, number(random, 720.0f), number(random, 5.0f), number(random, 5.0f), number(random, 5.0f)};
}
static std::vector<uint32_t> turns(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    for (uint32_t i = 0; i < 0x80; i += 4) word(rdram, kIn + i, number(random, 300.0f));
    return {kOut, kIn, static_cast<uint32_t>(random.between(-1, 7))};
}
static std::vector<uint32_t> perspective(uint8_t* rdram, Random& random, unsigned index) {
    dirty(rdram, random);
    // The clip scale has limits at near + far = 2 and 131072.
    float near = random.range(0.1f, 200.0f), far = near + random.range(1.0f, 30000.0f);
    if (index % 8 == 0) { near = 0.5f; far = random.range(1.4f, 1.6f); }
    if (index % 8 == 1) { near = 1024.0f; far = 130048.0f + static_cast<float>(random.between(-2, 2)) * 0.5f; }
    if (index % 8 == 2) { near = 100.0f; far = 1e6f; }
    if (index == 3) { near = 0.5f; far = 1.5f; }
    return {kOut, random.chance(15) ? 0 : kExtra, bits(random.range(10.0f, 120.0f)), bits(random.range(0.5f, 3.0f)),
            bits(near), bits(far), bits(random.chance(50) ? 1.0f : random.range(0.1f, 4.0f))};
}
static std::vector<uint32_t> box(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    std::vector<uint32_t> arguments{kOut};
    for (int axis = 0; axis < 3; ++axis) {
        const float low_side = random.range(-400.0f, 400.0f), size = random.range(0.5f, 800.0f);
        arguments.push_back(bits(low_side));
        arguments.push_back(bits(low_side + (random.chance(20) ? -size : size)));
    }
    arguments.push_back(bits(random.chance(50) ? 1.0f : random.range(0.1f, 4.0f)));
    return arguments;
}
static void view(std::vector<uint32_t>& arguments, Random& random) {
    float eye[3], at[3], up[3] = {0.0f, 0.0f, 0.0f};
    for (float& part : eye) part = random.range(-2000.0f, 2000.0f);
    for (int i = 0; i < 3; ++i) at[i] = eye[i];
    if (random.chance(40)) {  // along an axis, where the lights reach their limit
        const unsigned axis = random.below(3);
        at[axis] += random.chance(50) ? 64.0f : -64.0f;
        up[(axis + 1 + random.below(2)) % 3] = random.chance(50) ? 1.0f : -1.0f;
    } else {
        for (float& part : at) part += random.range(-500.0f, 500.0f);
        for (float& part : up) part = random.range(-1.0f, 1.0f);
    }
    for (const auto* vector : {&eye, &at, &up})
        for (float part : *vector) arguments.push_back(bits(part));
}
static std::vector<uint32_t> look(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    std::vector<uint32_t> arguments{kOut};
    view(arguments, random);
    return arguments;
}
static std::vector<uint32_t> look_with_lights(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    std::vector<uint32_t> arguments{kOut, kExtra};
    view(arguments, random);
    return arguments;
}
static std::vector<uint32_t> convert(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    for (uint32_t i = 0; i < 0x40; i += 4)
        word(rdram, kIn + i, random.chance(50) ? number(random, 32767.0f) : number(random, 1.5f));
    return {kIn, kOut};
}
static std::vector<uint32_t> convert_back(uint8_t* rdram, Random& random, unsigned) {
    dirty(rdram, random);
    for (uint32_t i = 0; i < 0x40; i += 4) word(rdram, kIn + i, random.next());
    return {kOut, kIn};
}

// The original keeps its up vector in its stack arguments, which belong to the
// called function. The harness compares those above the first four, so clear them.
template <Body body> static void clear_arguments(uint8_t* rdram, recomp_context* ctx) {
    body(rdram, ctx);
    for (uint32_t offset = 0x20; offset < 0x30; offset += 4) word(rdram, kGuestStack + offset, 0);
}
#define COMPARE_VIEW(symbol, base, cases, configure) \
    compare(#symbol, clear_arguments<symbol>, clear_arguments<symbol##_reference>, base, cases, configure, {})

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80073A34, base, 1000, turns, {});
    failed |= COMPARE_BODY(func_80075190, base, 1000, three, {});
    failed |= COMPARE_BODY(func_800751E4, base, 1000, three, {});
    failed |= COMPARE_BODY(func_80075230, base, 1000, three, {});
    failed |= COMPARE_BODY(func_80075278, base, 1000, three, {});
    // The unrolled loops always have a second pass. The clip scale fits a signed word.
    failed |= COMPARE_BODY(func_800752D0, base, 4000, perspective,
                           {0x800747b1u, 0x8007487cu, 0x800748acu, 0x800748adu, 0x800748d5u});
    failed |= COMPARE_BODY(func_80075500, base, 1000, perspective, {});
    failed |= COMPARE_BODY(func_80075560, base, 2000, box, {0x80074a3du});
    failed |= COMPARE_BODY(func_800756B4, base, 1000, box, {});
    failed |= COMPARE_BODY(func_80075E90, base, 3000, turn, {});
    failed |= COMPARE_BODY(func_80076024, base, 1000, turn, {});
    failed |= COMPARE_VIEW(func_80076080, base, 3000, look);
    failed |= COMPARE_BODY(func_80076338, base, 1000, look, {});
    failed |= COMPARE_VIEW(func_800763B0, base, 4000, look_with_lights);
    failed |= COMPARE_BODY(func_800767F0, base, 1000, look_with_lights, {});
    failed |= COMPARE_BODY(func_8007F830, base, 3000, convert, {0x8007ec6du, 0x8007eccdu});
    failed |= COMPARE_BODY(func_8007F930, base, 100, convert_back, {});
    failed |= COMPARE_BODY(func_8007F9B8, base, 100, convert_back, {});
    failed |= COMPARE_BODY(func_8007F9E8, base, 3000, convert_back, {});
    return failed;
}
