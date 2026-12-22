// USA car-to-car contact step parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_800657CC);

constexpr uint32_t kBodies = 0x800ce830u, kBodyStride = 0xe0;
constexpr uint32_t kContacts = 0x800cf648u, kContactCount = 0x800cf8d8u, kNearest = 0x800cf8e0u;
constexpr uint32_t kSeed = 0x800cf900u;  // the contact solver's stand-in draws from here
static uint32_t body(uint32_t index) { return kBodies + index * kBodyStride; }

static float from_bits(uint32_t value) { float f; std::memcpy(&f, &value, 4); return f; }

extern "C" {
// The oracle's car test; the guest makes the same decision itself.
int lambo_field_car(uint8_t* rdram, int object) {
    return object >= 0 && object < static_cast<int>(kVehicleCount) &&
           (get_half(rdram, vehicle(static_cast<uint32_t>(object))) & 8) != 0;
}
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
void func_80064FA8(uint8_t* rdram, recomp_context* ctx) {
    record("angle", rdram, {ctx->f12.u32l, ctx->f14.u32l});
    ctx->f0.fl = std::atan2(ctx->f12.fl, ctx->f14.fl);
}
void func_80037780(uint8_t* rdram, recomp_context* ctx) {
    record("to world", rdram, {low(ctx->r4)});
    const float x = get_float(rdram, 0x8009884c), z = get_float(rdram, 0x800988d8);
    floating(rdram, 0x8009884c, z * 0.75f + x);
    floating(rdram, 0x800988d8, z - x * 0.5f);
}
void func_8005E660(uint8_t* rdram, recomp_context*) {
    std::vector<uint32_t> entered;
    for (uint32_t i = 0; i < 16 * kBodyStride; i += 4) entered.push_back(static_cast<uint32_t>(get_word(rdram, kBodies + i)));
    record("solve", rdram, std::move(entered));
    Random random{static_cast<uint32_t>(get_word(rdram, kSeed)) | 1u};
    const int count = random.between(0, 6);
    word(rdram, kContactCount, static_cast<uint32_t>(count));
    for (uint32_t i = 0; i < 6; ++i) {
        word(rdram, kContacts + i * 0x1c, random.below(16));
        word(rdram, kContacts + i * 0x1c + 8, random.below(5));
    }
    for (uint32_t i = 0; i < 16; ++i) {
        floating(rdram, body(i) + 0x0c, random.range(-7000.0f, 7000.0f));
        floating(rdram, body(i) + 0x10, random.range(-7000.0f, 7000.0f));
        const float push = random.pick({0, 1, 20, 100, 200}) * 1.0f;
        for (uint32_t axis = 0; axis < 2; ++axis) floating(rdram, body(i) + 0x24 + axis * 4, random.range(-push, push));
        word(rdram, body(i) + 0x2c, 0);
        if (random.chance(50)) {
            word(rdram, body(i) + 0xa4, 1);
            floating(rdram, body(i) + 0x34, random.pick({0, 1, 1}) ? random.range(-1.0f, 1.0f) : random.range(-0.009f, 0.009f));
        }
    }
    if (random.chance(15)) {  // a contact exactly at the camera
        const uint32_t at = random.below(16);
        for (uint32_t i = 0; i < 6; ++i) word(rdram, kContacts + i * 0x1c, at);
        word(rdram, 0x80900804, static_cast<uint32_t>(get_word(rdram, body(at) + 0x0c)));
        word(rdram, 0x80900604, static_cast<uint32_t>(get_word(rdram, body(at) + 0x10)));
    }
}
void func_8005FABC(uint8_t* rdram, recomp_context* ctx) {
    record("nearest", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    word(rdram, kNearest, reply(4) ? low(ctx->r4) : reply(16));
}
void func_80063DF8(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t from[] = {low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    const uint32_t to[] = {stacked(rdram, ctx, 0x10), stacked(rdram, ctx, 0x14), stacked(rdram, ctx, 0x18)};
    record("difference", rdram, {from[0], from[1], from[2], to[0], to[1], to[2]});
    floating(rdram, low(ctx->r4), from_bits(to[0]) - from_bits(from[0]));
    floating(rdram, low(ctx->r4) + 4, from_bits(to[1]) - from_bits(from[1]));
    word(rdram, low(ctx->r4) + 8, 0);
    ctx->r2 = ctx->r4;
}
void func_8006424C(uint8_t* rdram, recomp_context* ctx) {
    record("length", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    const float a = from_bits(low(ctx->r4)), b = from_bits(low(ctx->r5)), c = from_bits(low(ctx->r6));
    ctx->f0.fl = std::sqrt(a * a + b * b + c * c);
}
void func_80064F64(uint8_t* rdram, recomp_context* ctx) { math("absolute", rdram, ctx, std::fabs); }
void func_80065678(uint8_t* rdram, recomp_context* ctx) {
    record("sign", rdram, {ctx->f12.u32l, ctx->f14.u32l});
    ctx->f0.fl = ctx->f14.fl < 0 ? -std::fabs(ctx->f12.fl) : std::fabs(ctx->f12.fl);
}
void func_80075730(uint8_t* rdram, recomp_context* ctx) { math("sine", rdram, ctx, std::sin); }
void func_800758F0(uint8_t* rdram, recomp_context* ctx) { math("cosine", rdram, ctx, std::cos); }
}

static std::vector<uint32_t> field(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    // Up to 16 cars and some scenery in one list, in a shuffled order.
    const int objects = random.chance(3) ? 0 : random.between(1, 24);
    std::array<uint32_t, 64> order;
    for (uint32_t i = 0; i < 64; ++i) order[i] = i;
    for (uint32_t i = 0; i < 24; ++i) std::swap(order[i], order[i + random.below(64 - i)]);
    int cars = 0;
    half(rdram, 0x800a5ee0, objects ? static_cast<int>(order[0]) : -1);
    for (int i = 0; i < objects; ++i) {
        const uint32_t v = vehicle(order[static_cast<size_t>(i)]);
        const bool car = cars < 16 && random.chance(75);
        const int channel = car ? ++cars : random.pick({0, -1, 13, 20});
        half(rdram, v, channel > 12 && car ? 8 : 0);
        half(rdram, v + 0x0e, channel);
        half(rdram, v + 0x06, i + 1 < objects ? static_cast<int>(order[static_cast<size_t>(i + 1)]) : -1);
        half(rdram, v + 0x12, random.between(0, 7));
        for (uint32_t offset : {0x14u, 0x18u, 0x1cu}) floating(rdram, v + offset, random.range(-9000.0f, 9000.0f));
        for (uint32_t offset : {0x6cu, 0x74u, 0x40u, 0x44u, 0x64u, 0x68u}) floating(rdram, v + offset, random.range(-1.0f, 1.0f));
    }
    for (uint32_t i = 0; i < 16; ++i) {
        for (uint32_t offset = 0; offset < kBodyStride; offset += 4) word(rdram, body(i) + offset, 0x3f800000u + i * 977u + offset);
        word(rdram, body(i) + 0xa4, random.chance(30));
    }
    for (uint32_t channel = 1; channel < 17; ++channel) half(rdram, racer(channel) + 2, random.between(0, 2));
    half(rdram, 0x800ce7ac, random.between(2, 16));
    word(rdram, 0x8008c190, static_cast<uint32_t>(random.pick({0, 0, 0, 1, 4})));
    floating(rdram, 0x80900604, random.range(-7000.0f, 7000.0f));
    floating(rdram, 0x80900804, random.range(-7000.0f, 7000.0f));
    const float turn = random.range(-3.14f, 3.14f);
    // A unit vector in the game; a longer one also gives negative pans.
    const float length = random.chance(80) ? 1.0f : 3.0f;
    floating(rdram, 0x80900d04, length * std::cos(turn));
    floating(rdram, 0x80900c04, length * std::sin(turn));
    for (uint32_t i = 0; i < 4; ++i) {
        word(rdram, 0x800a3a30u + i * 4, 0);
        word(rdram, 0x800a3a40u + i * 4, static_cast<uint32_t>(random.pick({0, 30, 60, 96, 100})));
    }
    word(rdram, kSeed, random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_800657CC, base, 4000, field, {
        // A pan of 2^31 or more, in both copies of the unsigned conversion.
        0x80065598, 0x800655cc, 0x800655cd, 0x80065914, 0x80065948, 0x80065949,
        // Rumble above 2, after it was limited to 1.6.
        0x80065d39});
}
