// USA contact solver parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80060DE4);

constexpr uint32_t kBodies = 0x800ce830u, kBodyStride = 0xe0, kGroupCars = 0x800cf8e0u;
constexpr uint32_t kContacts = 0x800cf638u, kContactStride = 0x1c, kContactCount = 0x800cf8d8u;
constexpr uint32_t kRow = 24;       // floats in one matrix row
static uint32_t body(uint32_t index) { return kBodies + index * kBodyStride; }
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
static Vector vector_at(uint8_t* rdram, uint32_t at) {
    return {get_float(rdram, at), get_float(rdram, at + 4), get_float(rdram, at + 8)};
}
static void set_vector(uint8_t* rdram, uint32_t at, const Vector& v) {
    for (uint32_t i = 0; i < 3; ++i) floating(rdram, at + i * 4, v[i]);
}
// Records a call with every body as the service would see it. A pointer to the
// caller's own stack is recorded as 0, because the two frames differ.
static void note(const char* name, uint8_t* rdram, std::vector<uint32_t> arguments, std::initializer_list<Vector> vectors = {}) {
    for (const Vector& v : vectors)
        for (float f : v) arguments.push_back(bits(f));
    uint32_t digest = 2166136261u;
    for (uint32_t i = 0; i < 16 * kBodyStride; i += 4)
        digest = (digest ^ static_cast<uint32_t>(get_word(rdram, kBodies + i))) * 16777619u;
    arguments.push_back(digest);
    record(name, rdram, std::move(arguments));
}
static uint32_t shared(uint32_t pointer) { return pointer >= 0x807f0000u && pointer < 0x80800000u ? 0 : pointer; }
static float some(int salt, float limit) {
    return (static_cast<float>((reply(20011) * static_cast<uint32_t>(salt * 2 + 1)) % 20011) / 10005.0f - 1.0f) * limit;
}
static void append(uint8_t* rdram, std::vector<uint32_t>& to, uint32_t at, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) to.push_back(static_cast<uint32_t>(get_word(rdram, at + i * 4)));
}
static void fill(uint8_t* rdram, uint32_t at, uint32_t count, float limit) {
    for (uint32_t i = 0; i < count; ++i) floating(rdram, at + i * 4, some(static_cast<int>(i), limit));
}
static void fill_system(uint8_t* rdram, uint32_t matrix, uint32_t count) {
    for (uint32_t row = 0; row < count; ++row) fill(rdram, matrix + row * kRow * 4, count, 1000.0f + static_cast<float>(row));
}
static void system_values(const char* name, uint8_t* rdram, recomp_context* ctx, uint32_t count, std::vector<uint32_t> more) {
    more.push_back(count);
    for (uint32_t row = 0; row < count; ++row) append(rdram, more, low(ctx->r4) + row * kRow * 4, count);
    note(name, rdram, std::move(more));
    fill(rdram, low(ctx->r5), count, 500.0f);
}

extern "C" {
void func_80064104(uint8_t* rdram, recomp_context* ctx) {
    note("vector", rdram, {ctx->f12.u32l, ctx->f14.u32l, low(ctx->r6), shared(low(ctx->r7))});
    set_vector(rdram, low(ctx->r7), {ctx->f12.fl, ctx->f14.fl, from_bits(low(ctx->r6))});
}
void func_80064F64(uint8_t* rdram, recomp_context* ctx) { math("absolute", rdram, ctx, std::fabs); }
void func_80064FA8(uint8_t* rdram, recomp_context* ctx) {
    note("angle", rdram, {ctx->f12.u32l, ctx->f14.u32l});
    ctx->f0.fl = std::atan2(ctx->f12.fl, ctx->f14.fl);
}
void func_80064184(uint8_t* rdram, recomp_context* ctx) {
    Vector v = vector_at(rdram, low(ctx->r4));
    note("normalize", rdram, {}, {v});
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (length != 0) for (float& f : v) f /= length;
    set_vector(rdram, low(ctx->r4), v);
}
void func_8006424C(uint8_t* rdram, recomp_context* ctx) {
    const Vector v = vector(rdram, ctx, 0);
    note("length", rdram, {}, {v});
    ctx->f0.fl = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}
void func_8006406C(uint8_t* rdram, recomp_context* ctx) {
    const Vector a = vector(rdram, ctx, 0), b = vector(rdram, ctx, 3);
    note("dot", rdram, {}, {a, b});
    ctx->f0.fl = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
void func_80063DF8(uint8_t* rdram, recomp_context* ctx) {
    const Vector from = vector(rdram, ctx, 1), to = vector(rdram, ctx, 4);
    note("difference", rdram, {}, {from, to});
    set_vector(rdram, low(ctx->r4), {to[0] - from[0], to[1] - from[1], to[2] - from[2]});
    ctx->r2 = ctx->r4;
}
void func_80063F3C(uint8_t* rdram, recomp_context* ctx) {
    const Vector a = vector(rdram, ctx, 1), b = vector(rdram, ctx, 4);
    note("cross", rdram, {}, {a, b});
    set_vector(rdram, low(ctx->r4), {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]});
    ctx->r2 = ctx->r4;
}
void func_80062B04(uint8_t* rdram, recomp_context* ctx) {
    note("point velocity", rdram, {low(ctx->r4), low(ctx->r6)}, {vector_at(rdram, low(ctx->r5)), vector(rdram, ctx, 3)});
    set_vector(rdram, low(ctx->r5), {some(0, 40.0f), some(1, 40.0f), 0.0f});
}
void func_8005EEA0(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments;
    for (int i = 0; i < 6; ++i) arguments.push_back(argument(rdram, ctx, i));
    note("approach", rdram, std::move(arguments));
    ctx->r2 = reply(3) != 0;
}
void func_80062854(uint8_t* rdram, recomp_context* ctx) {
    note("hit", rdram, {low(ctx->r4)}, {vector(rdram, ctx, 5), vector(rdram, ctx, 8)});
    for (int i = 0; i < 4; ++i) floating(rdram, argument(rdram, ctx, i + 1), some(i, 60.0f));
}
void func_80062C34(uint8_t* rdram, recomp_context* ctx) {
    note("direction", rdram, {ctx->f12.u32l, ctx->f14.u32l});
    const float angle = ctx->f12.fl, length = ctx->f14.fl;
    floating(rdram, low(ctx->r6), std::cos(angle) * length);
    floating(rdram, low(ctx->r7), std::sin(angle) * length);
}
void func_8005EBF4(uint8_t* rdram, recomp_context* ctx) {
    note("turn", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    floating(rdram, body(low(ctx->r4)) + 0x34, some(0, 0.05f));
}
void func_80063A60(uint8_t* rdram, recomp_context* ctx) {
    note("new velocity", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    const uint32_t b = body(low(ctx->r4));
    floating(rdram, b + 0x24, from_bits(low(ctx->r5)) - get_float(rdram, b + 0x18));
    floating(rdram, b + 0x28, from_bits(low(ctx->r6)) - get_float(rdram, b + 0x1c));
}
void func_80063D58(uint8_t* rdram, recomp_context* ctx) {
    const Vector direction = vector(rdram, ctx, 1);
    note("move", rdram, {low(ctx->r4), stacked(rdram, ctx, 0x10)}, {direction});
    const uint32_t b = body(low(ctx->r4));
    for (uint32_t axis = 0; axis < 2; ++axis)
        floating(rdram, b + 0x0c + axis * 4, get_float(rdram, b + 0x0c + axis * 4) + direction[axis] * 0.125f);
}
void func_8005FABC(uint8_t* rdram, recomp_context* ctx) {
    note("group", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    const uint32_t count = reply(9), first = reply(16);
    for (uint32_t i = 0; i < count; ++i) word(rdram, kGroupCars + i * 4, (first + i * 3) % 16);
    word(rdram, low(ctx->r7), count);
}
void func_80063AE8(uint8_t* rdram, recomp_context* ctx) {
    note("held contact", rdram, {low(ctx->r4)});
    word(rdram, low(ctx->r5), reply(static_cast<uint32_t>(get_word(rdram, kContactCount))));
}
void func_80062CFC(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t count = static_cast<uint32_t>(get_word(rdram, low(ctx->r5))) + 1;
    note("held system", rdram, {count});
    word(rdram, low(ctx->r5), count);
    fill_system(rdram, low(ctx->r4), count);
}
void func_80062E9C(uint8_t* rdram, recomp_context* ctx) {
    system_values("held z", rdram, ctx, static_cast<uint32_t>(get_word(rdram, low(ctx->r6))), {low(ctx->r7)});
}
void func_800632C8(uint8_t* rdram, recomp_context* ctx) {
    system_values("held x", rdram, ctx, static_cast<uint32_t>(get_word(rdram, low(ctx->r6))), {low(ctx->r7)});
}
void func_800636F4(uint8_t* rdram, recomp_context* ctx) {
    note("group system", rdram, {low(ctx->r5)});
    fill_system(rdram, low(ctx->r4), low(ctx->r5));
}
void func_80063810(uint8_t* rdram, recomp_context* ctx) { system_values("group z", rdram, ctx, low(ctx->r6), {}); }
void func_80063950(uint8_t* rdram, recomp_context* ctx) { system_values("group x", rdram, ctx, low(ctx->r6), {}); }
void func_80064294(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t count = low(ctx->r6);
    std::vector<uint32_t> arguments{count};
    for (uint32_t row = 0; row < count; ++row) append(rdram, arguments, low(ctx->r4) + row * kRow * 4, count);
    append(rdram, arguments, low(ctx->r5), count);
    note("solve", rdram, std::move(arguments));
    // Speeds below and above the start of the group step, and a standing group.
    static constexpr float limits[] = {0.05f, 100.0f, 1500.0f, 4000.0f};
    fill(rdram, low(ctx->r7), count, limits[reply(4)]);
}
void func_8005ED04(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t count = low(ctx->r4), z = low(ctx->r7), x = stacked(rdram, ctx, 0x10);
    std::vector<uint32_t> arguments{count, low(ctx->r5), low(ctx->r6), stacked(rdram, ctx, 0x14)};
    append(rdram, arguments, z, count);
    append(rdram, arguments, x, count);
    note("spread", rdram, std::move(arguments));
    for (uint32_t i = 0; i < count; i += 2) {
        floating(rdram, z + i * 4, get_float(rdram, z + i * 4) * 0.75f);
        floating(rdram, x + i * 4, get_float(rdram, x + i * 4) * -0.5f);
    }
}
}

static std::vector<uint32_t> field(uint8_t* rdram, Random& random, unsigned) {
    const float spread = random.pick({0, 1}) ? 6000.0f : 400.0f;
    for (uint32_t i = 0; i < 16; ++i) {
        for (uint32_t offset = 0; offset < kBodyStride; offset += 4) word(rdram, body(i) + offset, 0x3f800000u + i * 977u + offset);
        for (uint32_t axis = 0; axis < 2; ++axis) {
            const float at = random.range(-spread, spread);
            floating(rdram, body(i) + 0x0c + axis * 4, at);
            floating(rdram, body(i) + 0x18 + axis * 4, random.range(-60.0f, 60.0f));
            floating(rdram, body(i) + 0xd4 + axis * 4, random.range(-90.0f, 90.0f));
            for (uint32_t corner = 0; corner < 4; ++corner)
                floating(rdram, body(i) + 0x38 + corner * 12 + axis * 4, at + random.range(-250.0f, 250.0f));
        }
        for (uint32_t offset : {0x14u, 0x20u, 0x40u, 0x4cu, 0x58u, 0x64u}) word(rdram, body(i) + offset, 0);
        floating(rdram, body(i) + 0x34, random.pick({0, 1}) ? random.range(-0.02f, 0.02f) : random.range(-1.0f, 1.0f));
        word(rdram, body(i) + 0xa4, random.chance(50));
        floating(rdram, body(i) + 0xd0, 300.0f);
        floating(rdram, body(i) + 0xdc, random.chance(40) ? -1.0e10f : 0.0f);
    }
    half(rdram, 0x800ce7ac, random.pick({0, 2, 4, 8, 16, 16}));
    const uint32_t count = random.below(7);
    word(rdram, kContactCount, count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t contact = kContacts + i * kContactStride, first = random.below(16);
        const uint32_t second = (first + 1 + random.below(15)) % 16;
        word(rdram, contact, random.chance(50) ? first : second);
        for (uint32_t axis = 0; axis < 2; ++axis)
            floating(rdram, contact + 4 + axis * 4,
                     get_float(rdram, body(first) + 0x0c + axis * 4) + random.range(-900.0f, 900.0f));
        word(rdram, contact + 12, 0);
        word(rdram, contact + 16, first);
        word(rdram, contact + 20, second);
        word(rdram, contact + 24, static_cast<uint32_t>(random.pick({0, 1, 2, 2, 2, 3, 4, 4, 5, 5})));
    }
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80060DE4, base, 4000, field, {
        // An empty group that moves: its highest speed stays at -10.
        0x800619f9, 0x80061aa5});
}
