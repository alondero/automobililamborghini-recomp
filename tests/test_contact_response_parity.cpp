// Parity of the contact step's per-car answers against their generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8005EBF4);
PARITY_BODY(func_8005EEA0);
PARITY_BODY(func_8005F12C);
PARITY_BODY(func_8005F524);
PARITY_BODY(func_80062854);
PARITY_BODY(func_80062B04);
PARITY_BODY(func_80062C34);
PARITY_BODY(func_80063A60);
PARITY_BODY(func_80063D58);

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

extern "C" {
void func_80064104(uint8_t* rdram, recomp_context* ctx) {
    note("vector", rdram, {ctx->f12.u32l, ctx->f14.u32l, low(ctx->r6), shared(low(ctx->r7))});
    set_vector(rdram, low(ctx->r7), {ctx->f12.fl, ctx->f14.fl, from_bits(low(ctx->r6))});
}
void func_80064150(uint8_t* rdram, recomp_context* ctx) {
    const Vector v = vector(rdram, ctx, 0);
    note("store", rdram, {shared(low(ctx->r7))}, {v});
    set_vector(rdram, low(ctx->r7), v);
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
void func_80063DF8(uint8_t* rdram, recomp_context* ctx) {
    const Vector from = vector(rdram, ctx, 1), to = vector(rdram, ctx, 4);
    note("difference", rdram, {}, {from, to});
    set_vector(rdram, low(ctx->r4), {to[0] - from[0], to[1] - from[1], 0.0f});
    ctx->r2 = ctx->r4;
}
void func_80063F3C(uint8_t* rdram, recomp_context* ctx) {
    const Vector a = vector(rdram, ctx, 1), b = vector(rdram, ctx, 4);
    note("cross", rdram, {}, {a, b});
    set_vector(rdram, low(ctx->r4),
               {a[1] * b[2] - b[1] * a[2], b[0] * a[2] - a[0] * b[2], a[0] * b[1] - b[0] * a[1]});
    ctx->r2 = ctx->r4;
}
void func_80075730(uint8_t* rdram, recomp_context* ctx) { math("sine", rdram, ctx, std::sin); }
void func_800758F0(uint8_t* rdram, recomp_context* ctx) { math("cosine", rdram, ctx, std::cos); }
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
        word(rdram, b + 0xc8, random.chance(25) ? random.below(5) : 0);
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

constexpr uint32_t kOut = 0x80300000u;
static float speed(Random& random) {
    return random.chance(10) ? 0.0f : random.chance(25) ? random.range(-0.02f, 0.02f) : random.range(-60.0f, 60.0f);
}
static void push(std::vector<uint32_t>& to, const Vector& v) { for (float f : v) to.push_back(bits(f)); }
static Vector ground(Random& random, float limit) { return {random.range(-limit, limit), random.range(-limit, limit), 0.0f}; }
// A point near a car, sometimes exactly at its middle.
static Vector near_car(uint8_t* rdram, Random& random, uint32_t car) {
    Vector v = vector_at(rdram, body(car) + 0x0c);
    if (!random.chance(5)) for (int axis = 0; axis < 2; ++axis) v[axis] += random.range(-250.0f, 250.0f);
    return v;
}
static void state(uint8_t* rdram, Random& random, unsigned index) {
    cars(rdram, random, index);
    contact_list(rdram, random, 16, random.below(25));
    for (uint32_t i = 0; i < 16; ++i) word(rdram, kOut + i * 4, 0x40400000u + i);
}
static std::vector<uint32_t> turn(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    const uint32_t car = random.below(16), c = random.below(24);
    set_vector(rdram, contact(c) + 4, near_car(rdram, random, car));
    return {car, c, random.chance(80), bits(speed(random)), bits(speed(random))};
}
static std::vector<uint32_t> approach(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    const uint32_t c = random.below(24), first = random.below(16), second = random.below(16);
    word(rdram, contact(c), random.pick({0, 1}) ? first : second);
    return {first, second, c, bits(speed(random)), bits(speed(random)), random.chance(50)};
}
static std::vector<uint32_t> side(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    const uint32_t second = random.below(16), first = random.below(16);
    std::vector<uint32_t> a{kOut, second, first, random.chance(50) ? first : second};
    push(a, ground(random, random.chance(10) ? 0.001f : 300.0f));
    return a;
}
static std::vector<uint32_t> spin(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    const uint32_t car = random.below(16);
    std::vector<uint32_t> a{car};
    push(a, near_car(rdram, random, car));
    a.insert(a.end(), {bits(speed(random)), bits(speed(random)), kOut + 4 * random.below(4)});
    return a;
}
static std::vector<uint32_t> bounce(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    std::vector<uint32_t> a{random.below(24), kOut, kOut + 4, kOut + 8, kOut + 12};
    push(a, {speed(random), speed(random), speed(random)});
    push(a, {speed(random), speed(random), speed(random)});
    return a;
}
static std::vector<uint32_t> point_speed(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    const uint32_t car = random.below(16);
    std::vector<uint32_t> a{car, kOut, bits(random.range(-1.0f, 1.0f))};
    push(a, near_car(rdram, random, car));
    return a;
}
static std::vector<uint32_t> split(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    float_arguments = {random.chance(15) ? 0.0f : random.range(-3.2f, 3.2f), random.chance(20) ? speed(random) : random.range(0.0f, 60.0f)};
    return {0, 0, kOut, kOut + 4};
}
static std::vector<uint32_t> set_speed(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    return {random.below(16), bits(speed(random)), bits(speed(random))};
}
static std::vector<uint32_t> move(uint8_t* rdram, Random& random, unsigned index) {
    state(rdram, random, index);
    std::vector<uint32_t> a{random.below(16)};
    push(a, ground(random, random.chance(10) ? 0.001f : 300.0f));
    a.push_back(bits(random.range(-300.0f, 300.0f)));
    return a;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_8005EBF4, base, 3000, turn, {});
    failed |= COMPARE_BODY(func_8005EEA0, base, 4000, approach, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8005F12C, base, 3000, side, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_8005F524, base, 4000, spin, {});
    failed |= COMPARE_BODY(func_80062854, base, 3000, bounce, {});
    failed |= COMPARE_BODY(func_80062B04, base, 3000, point_speed, {});
    failed |= COMPARE_BODY(func_80062C34, base, 3000, split, {});
    failed |= COMPARE_BODY(func_80063A60, base, 2000, set_speed, {});
    failed |= COMPARE_BODY(func_80063D58, base, 3000, move, {});
    return failed;
}
