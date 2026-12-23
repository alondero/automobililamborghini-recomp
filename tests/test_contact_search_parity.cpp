// Parity of the contact search against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8005E660);
PARITY_BODY(func_8005E86C);
PARITY_BODY(func_8005F81C);
PARITY_BODY(func_8005F874);
PARITY_BODY(func_8005F8D0);
PARITY_BODY(func_8005FABC);
PARITY_BODY(func_8005FB34);
PARITY_BODY(func_80060464);
PARITY_BODY(func_80064980);
PARITY_BODY(func_80065710);

constexpr uint32_t kBodies = 0x800ce830u, kBodyStride = 0xe0, kGroupSize = 0x800cf630u, kGroupCars = 0x800cf8e0u;
constexpr uint32_t kContacts = 0x800cf638u, kContactStride = 0x1c, kContactCount = 0x800cf8d8u;
constexpr uint32_t kField = 0x800ce7acu;
static uint32_t body(uint32_t index) { return kBodies + index * kBodyStride; }
static uint32_t contact(uint32_t index) { return kContacts + index * kContactStride; }
static uint32_t at(uint8_t* rdram, uint32_t a) { return static_cast<uint32_t>(get_word(rdram, a)); }
static float from_bits(uint32_t value) { float f; std::memcpy(&f, &value, 4); return f; }

using Vector = std::array<float, 3>;
// Argument `slot` and the next two: four registers, then the stack.
static uint32_t argument(uint8_t* rdram, recomp_context* ctx, int slot) {
    const gpr registers[] = {ctx->r4, ctx->r5, ctx->r6, ctx->r7};
    return slot < 4 ? low(registers[slot]) : stacked(rdram, ctx, slot * 4);
}
static Vector vector(uint8_t* rdram, recomp_context* ctx, int slot) {
    return {from_bits(argument(rdram, ctx, slot)), from_bits(argument(rdram, ctx, slot + 1)),
            from_bits(argument(rdram, ctx, slot + 2))};
}
static Vector vector_at(uint8_t* rdram, uint32_t a) {
    return {get_float(rdram, a), get_float(rdram, a + 4), get_float(rdram, a + 8)};
}
static void set_vector(uint8_t* rdram, uint32_t a, const Vector& v) {
    for (uint32_t i = 0; i < 3; ++i) floating(rdram, a + i * 4, v[i]);
}
static float size_of(const Vector& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static void note(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments,
                 std::initializer_list<Vector> vectors = {}) {
    for (const Vector& v : vectors) for (float f : v) arguments.push_back(bits(f));
    record(name, rdram, std::move(arguments));
}
// A pointer to the caller's own stack is recorded as 0, because the two frames differ.
static uint32_t shared(uint32_t pointer) { return pointer >= 0x807f0000u && pointer < 0x80800000u ? 0 : pointer; }
// Bodies, contacts and the group as a service would see them.
static uint32_t car_state(uint8_t* rdram) {
    uint32_t digest = 2166136261u;
    for (uint32_t a = kBodies; a < kGroupCars + 24 * 4; a += 4) digest = (digest ^ at(rdram, a)) * 16777619u;
    return digest;
}

extern "C" {
void func_80064104(uint8_t* rdram, recomp_context* ctx) {
    note("vector", rdram, {ctx->f12.u32l, ctx->f14.u32l, low(ctx->r6), shared(low(ctx->r7))});
    set_vector(rdram, low(ctx->r7), {ctx->f12.fl, ctx->f14.fl, from_bits(low(ctx->r6))});
}
void func_80064F64(uint8_t* rdram, recomp_context* ctx) { math("absolute", rdram, ctx, std::fabs); }
void func_8006424C(uint8_t* rdram, recomp_context* ctx) {
    const Vector v = vector(rdram, ctx, 0);
    note("length", rdram, {}, {v});
    ctx->f0.fl = size_of(v);
}
void func_8006406C(uint8_t* rdram, recomp_context* ctx) {
    const Vector a = vector(rdram, ctx, 0), b = vector(rdram, ctx, 3);
    note("dot", rdram, {}, {a, b});
    const float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    ctx->f0.fl = std::fabs(dot) < 0.01f ? 0.0f : dot;
}
void func_80063DF8(uint8_t* rdram, recomp_context* ctx) {
    const Vector from = vector(rdram, ctx, 1), to = vector(rdram, ctx, 4);
    note("difference", rdram, {}, {from, to});
    set_vector(rdram, low(ctx->r4), {to[0] - from[0], to[1] - from[1], 0.0f});
    ctx->r2 = ctx->r4;
}
void func_80064FA8(uint8_t* rdram, recomp_context* ctx) {
    note("angle", rdram, {ctx->f12.u32l, ctx->f14.u32l});
    ctx->f0.fl = std::atan2(ctx->f12.fl, ctx->f14.fl);
}
void func_80065678(uint8_t* rdram, recomp_context* ctx) {
    note("sign", rdram, {ctx->f12.u32l, ctx->f14.u32l});
    ctx->f0.fl = ctx->f14.fl < 0 ? -std::fabs(ctx->f12.fl) : std::fabs(ctx->f12.fl);
}
void func_80060DE4(uint8_t* rdram, recomp_context*) { note("solve", rdram, {car_state(rdram)}); }
// Only the wall loop, which never adds a contact, would call these.
void func_80064150(uint8_t*, recomp_context*) { std::abort(); }
void func_80064EEC(uint8_t*, recomp_context*) { std::abort(); }
}

// Cars as oriented boxes in a small area, some on top of each other, and
// neighbouring fields that carry a pattern.
static void cars(uint8_t* rdram, Random& random, unsigned index) {
    const float spread = random.pick({0, 0, 1}) ? 3000.0f : 700.0f;
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t b = body(i);
        for (uint32_t offset = 0; offset < kBodyStride; offset += 4) word(rdram, b + offset, 0x3f800000u + i * 977u + offset);
        const bool twin = i > 0 && random.chance(10);
        const float z = twin ? get_float(rdram, body(i - 1) + 0x0c) : random.range(-spread, spread);
        const float x = twin ? get_float(rdram, body(i - 1) + 0x10) : random.range(-spread, spread);
        const float turn = twin || random.chance(15) ? 0.0f : random.range(-3.14f, 3.14f);
        const float side = random.chance(50) ? 90.0f : -90.0f;      // both ways round
        set_vector(rdram, b + 0x0c, {z, x, random.chance(20) ? random.range(-300.0f, 300.0f) : 0.0f});
        const float speed = random.chance(15) ? 0.0f : random.pick({0, 1}) ? 60.0f : 0.02f;
        set_vector(rdram, b + 0x18, {random.range(-speed, speed), random.range(-speed, speed), 0.0f});
        set_vector(rdram, b + 0x24, {random.range(-9.0f, 9.0f), random.range(-9.0f, 9.0f), random.range(-9.0f, 9.0f)});
        floating(rdram, b + 0x30, random.range(-3.1415927f, 3.1415927f));
        floating(rdram, b + 0x34, random.range(-1.0f, 1.0f));
        static constexpr float along[] = {160.0f, 160.0f, -160.0f, -160.0f}, across[] = {1.0f, -1.0f, -1.0f, 1.0f};
        for (uint32_t c = 0; c < 4; ++c) {
            const float l = along[c], w = across[c] * side;
            set_vector(rdram, b + 0x38 + c * 12, {z + std::cos(turn) * l - std::sin(turn) * w,
                                                 x + std::sin(turn) * l + std::cos(turn) * w, 0.0f});
        }
        word(rdram, b + 0xa4, static_cast<uint32_t>(random.pick({0, 1, 1, 2, 2})));
        floating(rdram, b + 0xa8, random.chance(70) ? 1000.0f : random.range(500.0f, 2500.0f));
        floating(rdram, b + 0xac, static_cast<float>(random.between(-1, 6)) * 0.5f);
        set_vector(rdram, b + 0xb0, {random.range(-1.0f, 1.0f), random.range(-1.0f, 1.0f), random.range(-1.0f, 1.0f)});
        word(rdram, b + 0xbc, random.chance(30));
        word(rdram, b + 0xc0, random.chance(60));
        word(rdram, b + 0xc8, random.chance(60) ? random.below(5) : 0);
        word(rdram, b + 0xcc, static_cast<uint32_t>(random.between(-1, 1)));
        floating(rdram, b + 0xd0, random.chance(80) ? 300.0f : random.range(50.0f, 500.0f));
        set_vector(rdram, b + 0xd4, {random.range(-9.0f, 9.0f), random.range(-9.0f, 9.0f), -1.0e10f});
    }
    half(rdram, kField, random.pick({0, 1, 2, 3, 4, 5, 8, 16}));
    (void)index;
}

// Contacts between the first `cars_used` cars; some of a car with itself.
static void contact_list(uint8_t* rdram, Random& random, uint32_t cars_used, uint32_t count) {
    word(rdram, kContactCount, count);
    for (uint32_t i = 0; i < 24; ++i) {
        const uint32_t c = contact(i), first = random.below(cars_used);
        const uint32_t second = random.chance(12) ? first : random.below(cars_used);
        word(rdram, c, random.chance(50) ? first : second);
        const float scale = random.chance(50) ? 1.0f : 400.0f;
        set_vector(rdram, c + 4, {random.range(-scale, scale), random.range(-scale, scale), 0.0f});
        word(rdram, c + 16, first);
        word(rdram, c + 20, second);
        word(rdram, c + 24, static_cast<uint32_t>(random.pick({0, 1, 2, 2, 2, 3, 4, 4, 5, -1})));
    }
    word(rdram, kGroupSize, random.below(16));
}

constexpr uint32_t kOut = 0x80300000u;
static void state(uint8_t* rdram, Random& random, unsigned index) {
    cars(rdram, random, index);
    contact_list(rdram, random, random.pick({2, 5, 9, 16}), random.below(25));
    for (uint32_t i = 0; i < 64; ++i) word(rdram, kOut + i * 4, 0x40400000u + i);
}
static std::vector<uint32_t> field(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    // Every car in one heap: more contacts than the list holds.
    if (index % 25 == 0) {
        half(rdram, kField, 16);
        for (uint32_t i = 0; i < 16; ++i)
            for (uint32_t a = 0x0c; a <= 0x5c; a += a == 0x0c ? 0x2c : 12)
                for (uint32_t axis = 0; axis < 2; ++axis)
                    floating(rdram, body(i) + a + axis * 4, get_float(rdram, body(i) + a + axis * 4) * 0.125f);
    }
    return {};
}
static std::vector<uint32_t> course(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    const uint32_t car = random.below(16);
    // Along the car, backwards, across it, or any way.
    const float turn = get_float(rdram, body(car) + 0x30) +
        (random.chance(70) ? static_cast<float>(random.between(0, 3)) * 1.5707964f + random.range(-0.02f, 0.02f)
                           : random.range(-3.2f, 3.2f));
    const float speed = random.chance(10) ? 0.005f : random.range(0.0f, 60.0f);
    return {car, bits(std::cos(turn) * speed), bits(std::sin(turn) * speed)};
}
static std::vector<uint32_t> heading(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    floating(rdram, kOut, random.range(-3.2f, 3.2f));
    return {kOut, random.below(3)};
}
static std::vector<uint32_t> mark(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    return {random.below(16), random.below(25), static_cast<uint32_t>(random.pick({4, 4, 4, 5, 2}))};
}
static std::vector<uint32_t> gather(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    word(rdram, kGroupSize, 0);
    if (random.chance(60)) for (uint32_t i = 0; i < 16; ++i) word(rdram, body(i) + 0xbc, 0);
    return {random.below(16), random.below(25), static_cast<uint32_t>(random.pick({0, 0, 0, 1, 3})), kOut};
}
static std::vector<uint32_t> overlap(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    const uint32_t a = random.below(16), b = (a + 1 + random.below(14)) % 16;
    return {body(a) + 0x38, body(b) + 0x38, kOut, kOut + 0x20};
}

// The original repeats a walk while its result is not 0, and it always is 0: the
// first test is always taken and the one at the end of the loop never runs.
#define REPEATS(first, again) first, again, (again) + 1

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_8005E660, base, 300, field, {});
    failed |= COMPARE_BODY(func_8005E86C, base, 5000, course, {});
    failed |= COMPARE_BODY(func_8005F81C, base, 1000, heading, {});
    failed |= COMPARE_BODY(func_8005F874, base, 2000, mark, {REPEATS(0x8005ec98, 0x8005ecb0)});
    failed |= COMPARE_BODY(func_8005F8D0, base, 4000, mark,
        {REPEATS(0x8005ed84, 0x8005edb4), REPEATS(0x8005ee4c, 0x8005ee7c)}, 1, kInteger);
    failed |= COMPARE_BODY(func_8005FABC, base, 2000, gather, {REPEATS(0x8005eeec, 0x8005ef04)});
    failed |= COMPARE_BODY(func_8005FB34, base, 4000, gather,
        {REPEATS(0x8005f0d4, 0x8005f104), REPEATS(0x8005f2b0, 0x8005f2e0)}, 1, kInteger);
    failed |= COMPARE_BODY(func_80060464, base, 700, field, {
        0x8005f909,                                                 // an inner loop always has a car
        0x8005ff14, 0x80060118, 0x80060119, 0x80060184, 0x80060185  // the wall test is a constant 0
    });
    failed |= COMPARE_BODY(func_80064980, base, 4000, overlap, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80065710, base, 500, field, {});
    return failed;
}
