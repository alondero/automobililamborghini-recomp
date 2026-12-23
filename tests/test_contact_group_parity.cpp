// Parity of the equations for a group of cars against their generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8005ED04);
PARITY_BODY(func_8005FF48);
PARITY_BODY(func_8005FF9C);
PARITY_BODY(func_8006002C);
PARITY_BODY(func_80062CFC);
PARITY_BODY(func_80062E9C);
PARITY_BODY(func_800632C8);
PARITY_BODY(func_800636F4);
PARITY_BODY(func_80063810);
PARITY_BODY(func_80063950);
PARITY_BODY(func_80063AE8);
PARITY_BODY(func_80064294);
PARITY_BODY(func_800644A0);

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
void func_80064184(uint8_t* rdram, recomp_context* ctx) {
    Vector v = vector_at(rdram, low(ctx->r4));
    note("normalize", rdram, {}, {v});
    const float length = size_of(v);
    for (float& f : v) f = length > 0.01f ? f / length : 0.0f;
    set_vector(rdram, low(ctx->r4), v);
}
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
void func_80063F3C(uint8_t* rdram, recomp_context* ctx) {
    const Vector a = vector(rdram, ctx, 1), b = vector(rdram, ctx, 4);
    note("cross", rdram, {}, {a, b});
    set_vector(rdram, low(ctx->r4),
               {a[1] * b[2] - b[1] * a[2], b[0] * a[2] - a[0] * b[2], a[0] * b[1] - b[0] * a[1]});
    ctx->r2 = ctx->r4;
}
void func_8005EEA0(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments;
    for (int slot = 0; slot < 6; ++slot) arguments.push_back(argument(rdram, ctx, slot));
    arguments.push_back(car_state(rdram));
    note("approach", rdram, std::move(arguments));
    ctx->r2 = reply(5) < 2;
}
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
        word(rdram, b + 0xc8, random.chance(0) ? random.below(5) : 0);
        word(rdram, b + 0xcc, static_cast<uint32_t>(random.between(-1, 1)));
        floating(rdram, b + 0xd0, random.chance(80) ? 300.0f : random.range(50.0f, 500.0f));
        set_vector(rdram, b + 0xd4, {random.range(-9.0f, 9.0f), random.range(-9.0f, 9.0f), -1.0e10f});
    }
    half(rdram, kField, random.pick({0, 1, 2, 4, 8, 9, 16, 16}));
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

constexpr uint32_t kMatrix = 0x80300000u, kValues = 0x80301000u, kResult = 0x80301100u, kCount = 0x80301200u;
constexpr uint32_t kZ = 0x80301300u, kX = 0x80301400u, kRow = 96;

// A group of `count` different cars, and a matrix with zero, tiny and ordinary terms.
static uint32_t state(uint8_t* rdram, Random& random, unsigned index, uint32_t most) {
    cars(rdram, random, index);
    const uint32_t count = random.below(most + 1);
    contact_list(rdram, random, std::max(count, 1u), random.below(13));
    const uint32_t first = random.below(16), step = random.pick({0, 1}) ? 3 : 5;
    for (uint32_t i = 0; i < 24; ++i) {
        word(rdram, kGroupCars + i * 4, (first + i * step) % 16);
        for (uint32_t a : {kZ, kX, kValues, kResult}) floating(rdram, a + i * 4, random.range(-60.0f, 60.0f));
    }
    // Contacts name cars of the group.
    for (uint32_t i = 0; i < 24; ++i)
        for (uint32_t offset : {0u, 16u, 20u})
            word(rdram, contact(i) + offset, at(rdram, kGroupCars + at(rdram, contact(i) + offset) * 4));
    const uint32_t kind = random.below(4);
    for (uint32_t i = 0; i < 24 * 24; ++i) {
        const float v = random.range(-30.0f, 30.0f);
        const unsigned form = random.below(10);
        floating(rdram, kMatrix + i * 4, kind == 0 || (kind == 1 && form > 4) ? v : form < 4 ? 0.0f : form == 4 ? 1.0e-3f * v
                 : form == 5 ? 1.0e-11f : form < 8 ? -1.0f : v);
    }
    word(rdram, kCount, count);
    return count;
}
// The system the game builds: masses, then one difference in each row. For a full
// matrix also plain small terms, whose determinant still fits a float.
static void ordinary_matrix(uint8_t* rdram, Random& random, bool real) {
    for (uint32_t row = 0; row < 24; ++row)
        for (uint32_t i = 0; i < 24; ++i)
            floating(rdram, kMatrix + row * kRow + i * 4, !real ? random.range(-2.0f, 2.0f) : row == 0 ? random.range(500.0f, 2500.0f)
                     : i == 0 ? -1.0f : i == row ? 1.0f : 0.0f);
}
static std::vector<uint32_t> restore(uint8_t* rdram, Random& random, unsigned index) {
    const uint32_t count = state(rdram, random, index, 9);
    return {count, at(rdram, kContactCount), kGroupCars, kZ, kX,
            random.chance(50) ? 0xffffffffu : random.below(12)};
}
static std::vector<uint32_t> place(uint8_t* rdram, Random& random, unsigned index) {
    const uint32_t count = state(rdram, random, index, 16);
    return {random.chance(80) ? at(rdram, kGroupCars + random.below(std::max(count, 1u)) * 4) : random.below(20), count};
}
static std::vector<uint32_t> walk(uint8_t* rdram, Random& random, unsigned index) {
    const uint32_t count = std::max(state(rdram, random, index, 9), 1u), i = random.below(count);
    return {i, at(rdram, kGroupCars + i * 4), at(rdram, kContactCount), count, kZ, kX, random.chance(50)};
}
static std::vector<uint32_t> held_system(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index, 16);
    return {kMatrix, kCount};
}
// The count includes the holder here. An empty group would divide 0 by 0, and a
// contact always gives at least one car.
static std::vector<uint32_t> held_side(uint8_t* rdram, Random& random, unsigned index) {
    word(rdram, kCount, std::max(state(rdram, random, index, 16), 1u) + 1);
    return {kMatrix, kValues, kCount, random.below(24)};
}
static std::vector<uint32_t> plain_system(uint8_t* rdram, Random& random, unsigned index) {
    const uint32_t count = state(rdram, random, index, 16);
    return {kMatrix, count};
}
static std::vector<uint32_t> right_side(uint8_t* rdram, Random& random, unsigned index) {
    const uint32_t count = state(rdram, random, index, 16);
    return {kMatrix, kValues, count};
}
static std::vector<uint32_t> held_contact(uint8_t* rdram, Random& random, unsigned index) {
    return {state(rdram, random, index, 6), kResult};
}
static std::vector<uint32_t> solve(uint8_t* rdram, Random& random, unsigned index) {
    uint32_t count = state(rdram, random, index, 7);
    if (index % 1000 == 0) count = 24;
    if (index % 1000 == 0 || index % 4 == 1) ordinary_matrix(rdram, random, index % 2000 != 0);
    return {kMatrix, kValues, count, kResult};
}
static std::vector<uint32_t> determinant(uint8_t* rdram, Random& random, unsigned index) {
    uint32_t count = state(rdram, random, index, 7);
    if (index % 250 == 0) count = 24;
    if (index % 250 == 0 || index % 4 == 1) ordinary_matrix(rdram, random, index % 500 != 0);
    return {kMatrix, count};
}

// The original repeats a walk while its result is not 0, and it always is 0: the
// first test is always taken and the one at the end of the loop never runs.
#define REPEATS(first, again) first, again, (again) + 1

// The other listed outcomes skip a loop that always has a pass: an inner loop with
// the limit of the outer one, or a loop over a held group, which has a car.
int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_8005ED04, base, 3000, restore, {});
    failed |= COMPARE_BODY(func_8005FF48, base, 2000, place, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8005FF9C, base, 2000, walk, {REPEATS(0x8005f3dc, 0x8005f40c)});
    failed |= COMPARE_BODY(func_8006002C, base, 4000, walk,
        {REPEATS(0x8005f5ec, 0x8005f638), REPEATS(0x8005f7d8, 0x8005f824)}, 1, kInteger);
    failed |= COMPARE_BODY(func_80062CFC, base, 2000, held_system, {0x800621fd});
    failed |= COMPARE_BODY(func_80062E9C, base, 3000, held_side, {0x800622f1, 0x80062505});
    failed |= COMPARE_BODY(func_800632C8, base, 3000, held_side, {0x8006271d, 0x80062931});
    failed |= COMPARE_BODY(func_800636F4, base, 2000, plain_system, {0x80062b81});
    failed |= COMPARE_BODY(func_80063810, base, 2000, right_side, {});
    failed |= COMPARE_BODY(func_80063950, base, 2000, right_side, {});
    failed |= COMPARE_BODY(func_80063AE8, base, 4000, held_contact, {});
    failed |= COMPARE_BODY(func_80064294, base, 4000, solve, {0x800636c5, 0x8006377d, 0x8006378d});
    failed |= COMPARE_BODY(func_800644A0, base, 6000, determinant,
        {0x800639b5, 0x80063a41, 0x80063afd, 0x80063c35}, 1, kFloat);
    return failed;
}
