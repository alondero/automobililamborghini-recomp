// USA pit crew animation parity against its generated ROM oracle.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_80071A10);

constexpr uint32_t kMatrices = 0x80300000u, kPose = 0x80310000u, kSaved = 0x80320000u, kJoints = 0x80330000u;
constexpr uint32_t kMeshes = 0x80331000u, kTurns = 0x80332000u, kActor = 0x80338000u, kKeys = 0x80339000u;
constexpr unsigned kTicks = 6;      // updates of one actor in a row

extern "C" {
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
void func_800673A0(uint8_t* rdram, recomp_context* ctx) { record("stop", rdram, {low(ctx->r4)}); }
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    fill_matrix(rdram, low(ctx->r4));
}
void func_80072EF8(uint8_t* rdram, recomp_context* ctx) {
    record("turn pose", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    fill_matrix(rdram, low(ctx->r6));
}
void func_80073A34(uint8_t* rdram, recomp_context* ctx) {
    record("first pose", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    for (uint32_t i = 0; i < low(ctx->r6); ++i) fill_matrix(rdram, low(ctx->r4) + i * 64);
}
}

static std::vector<uint32_t> actor(uint8_t* rdram, Random& random, unsigned index) {
    static std::vector<uint32_t> arguments;
    half(rdram, 0x800ce808, random.chance(10));
    word(rdram, 0x800a39cc, 0x80400000u + random.below(64) * 8);
    if (index % kTicks != 0) return arguments;
    const uint32_t player = random.below(2);
    // The scripts the original knows by address, or any other one.
    const uint32_t scripts[] = {0x8020ef18u + player * 936, 0x802072acu + player * 432, 0x80207ab0u + player * 336,
                                0x8020760cu + player * 432, 0x80207d50u + player * 336, 0x802019f4u + player * 480,
                                0x802022f8u + player * 432, 0x80201db4u + player * 480, 0x80202658u + player * 432};
    const uint32_t keys = random.chance(20) ? kKeys : random.pick(scripts);
    const uint32_t joints = random.chance(4) ? 0 : random.between(1, 6);
    const int last = random.between(2, 8);
    int time = 0;
    for (int i = 0; i <= last + 1; ++i) {
        const uint32_t key = keys + static_cast<uint32_t>(i) * 24;
        uint32_t flags = 0;
        for (uint32_t bit = 1; bit <= 0x20000; bit <<= 1)
            if (random.chance(bit == 4 ? 2 : bit == 8 ? 35 : 15)) flags |= bit;
        word(rdram, key, static_cast<uint32_t>(time));
        time += random.between(1, 5);
        word(rdram, key + 4, flags);
        byte(rdram, key + 8, random.between(0, 4));
        byte(rdram, key + 9, random.between(0, 3));
        for (uint32_t axis = 0; axis < 3; ++axis) floating(rdram, key + 12 + axis * 4, random.range(-90.0f, 90.0f));
    }
    for (uint32_t i = 0; i < joints; ++i) {
        word(rdram, kJoints + i * 16, random.below(4));
        for (uint32_t axis = 0; axis < 3; ++axis) floating(rdram, kJoints + i * 16 + 4 + axis * 4, random.range(-50.0f, 50.0f));
        word(rdram, kMeshes + i * 4, 0x80200000u + random.below(4096) * 8);
    }
    for (uint32_t i = 0; i < joints * static_cast<uint32_t>(last + 1) * 4; ++i)
        floating(rdram, kTurns + i * 4, random.range(-180.0f, 180.0f));
    for (uint32_t i = 0; i < joints * 16; ++i) word(rdram, kPose + i * 4, random.next());
    for (uint32_t i = 0; i < joints * 32; ++i) word(rdram, kSaved + i * 4, random.next());
    half(rdram, kActor, random.between(0, last - 1));
    half(rdram, kActor + 2, random.between(0, 5));
    half(rdram, kActor + 4, random.between(0, last - 1));
    half(rdram, kActor + 6, last);
    half(rdram, kActor + 8, static_cast<int>(joints));
    half(rdram, kActor + 10, random.between(0, last - 1));
    for (uint32_t axis = 0; axis < 3; ++axis) floating(rdram, kActor + 12 + axis * 4, random.range(-900.0f, 900.0f));
    for (uint32_t i = 0; i < 2; ++i) {
        byte(rdram, 0x8020fbcc + i, random.chance(5));
        byte(rdram, 0x8020fbd0 + i, random.chance(15));
        byte(rdram, 0x8020fbd4 + i, random.between(0, 5));
        byte(rdram, 0x8020fbd8 + i, random.between(0, 1));
        byte(rdram, 0x8020fbdc + i, random.between(0, 1));
    }
    for (uint32_t i = 0; i < 8; ++i) byte(rdram, 0x801126a8 + i, random.between(0, 1));
    arguments = {kMatrices, kPose, kSaved, kJoints, keys, kMeshes, kTurns, kActor, (random.next() << 8) | player};
    return arguments;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80071A10, base, 4000, actor, {
        // The conversion of a negative tick; it is an unsigned halfword.
        0x80071814}, kTicks);
}
