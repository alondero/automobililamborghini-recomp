// USA title screen, screen change and picture parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define SCREENS(X) X(80038110) X(800383A8) X(80038498) X(80038520) X(80038598) X(80038794) X(80038818) \
    X(80038BD8) X(80038C88) X(80038CD4) X(80038D20)
#define DECLARE(name) PARITY_BODY(func_##name);
SCREENS(DECLARE)
PARITY_BODY(func_800454DC);

constexpr uint32_t kMenuScreen = 0x80098560u, kMenuNext = 0x80098562u, kCursor = 0x800a39ccu;

extern "C" {
void func_80008E08(uint8_t* rdram, recomp_context* ctx) { record("load", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)}); }
void func_800389A4(uint8_t* rdram, recomp_context*) { record("menu scene", rdram, {}); }
void func_8003CD84(uint8_t* rdram, recomp_context*) { record("prepare screen", rdram, {}); }
void func_8004D468(uint8_t* rdram, recomp_context* ctx) {
    record("text", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    // It draws too, so the commands around it must keep their order.
    word(rdram, kCursor, static_cast<uint32_t>(get_word(rdram, kCursor)) + 8 * reply(4));
}
void func_80050274(uint8_t* rdram, recomp_context*) {
    record("leave", rdram, {static_cast<uint32_t>(get_half(rdram, 0x80301000u))});
    // The real one can open a screen.
    if (reply(4)) half(rdram, kMenuNext, static_cast<int>(reply(33)) - 7);
}
void func_80073DD0(uint8_t* rdram, recomp_context* ctx) { record("blank", rdram, {low(ctx->r4)}); }
void func_80075C60(uint8_t* rdram, recomp_context* ctx) { record("video mode", rdram, {low(ctx->r4)}); }
}

static uint32_t narrow(Random& random, int value) {
    return random.chance(25) ? (random.next() & 0xffff0000u) | (static_cast<uint32_t>(value) & 0xffffu)
                             : static_cast<uint32_t>(value);
}

static std::vector<uint32_t> screen(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, 0x8008c184u, random.between(0, 1));
    word(rdram, 0x800a39c8u, 0x80200000u + random.below(0x1000) * 16);
    for (uint32_t i = 0; i < 2; ++i) word(rdram, 0x800c6c20u + i * 0x7a50, 0x8036a000u + random.below(3) * 0x4b000);
    word(rdram, kCursor, 0x80310000u);
    word(rdram, 0x80000300u, random.pick({0, 1, 1, 2, 2, 3}));
    for (uint32_t i = 0; i < 8; ++i) word(rdram, 0x801e9eb0u + i * 4, 0x801f9100u + random.below(64) * 4);
    for (uint32_t i = 0; i < 6; ++i) half(rdram, 0x800986aeu + i * 2, random.between(-2, 7));
    half(rdram, 0x800985acu, random.pick({0, 0, 1, 2, 49, 50, 51, 52, 180, 200, -1, -32768}));
    half(rdram, 0x800a2d04u, random.between(-32, 32));
    half(rdram, 0x800a2d06u, random.between(0, 30));
    half(rdram, 0x800a2d08u, random.pick({0, 0, 1, 128, 255, -1}));
    half(rdram, 0x800ce6acu, random.pick({1, 2, 3, 4, 5, 5, 5, 6, 7}));
    half(rdram, 0x800ce6b0u, random.between(0, 4));
    half(rdram, 0x800985aeu, random.between(1, 9));
    half(rdram, 0x800a39dau, random.between(-1, 3));
    half(rdram, 0x800a3a58u, random.pick({0, 1, 1, 256, -1}));
    half(rdram, kMenuNext, random.between(-7, 31));
    half(rdram, 0x80301000u, random.between(0, 1000));
    for (uint32_t a = 0x80098592u; a < 0x8009859cu; a += 2) half(rdram, a, random.between(-255, 255));
    return {};
}

static std::vector<uint32_t> change(uint8_t* rdram, Random& random, unsigned index) {
    screen(rdram, random, index);
    const int now = random.between(0, 29), depth = random.between(0, 11);
    half(rdram, kMenuScreen, now);
    half(rdram, 0x80098564u, depth);
    for (uint32_t i = 0; i < 12; ++i) half(rdram, 0x80098568u + i * 2, random.between(-1, 29));
    if (random.chance(25)) half(rdram, 0x80098568u + static_cast<uint32_t>(depth) * 2, now);
    return {narrow(random, random.chance(10) ? now : random.chance(20) ? random.between(-7, -1) : random.between(0, 31))};
}

static std::vector<uint32_t> picture(uint8_t* rdram, Random& random, unsigned index) {
    screen(rdram, random, index);
    const int width = random.chance(10) ? random.between(-5, 0) : random.between(1, 340);
    const int height = random.chance(10) ? random.between(-5, 0) : random.between(1, 100);
    const uint32_t piece = random.chance(50) ? 64 : random.between(8, 400);
    const uint32_t rows = random.chance(50) ? 16 : random.between(1, 130);
    return {0x801e0000u + random.below(0x4000) * 8, narrow(random, random.between(-40, 330)),
            narrow(random, random.between(-40, 250)), narrow(random, static_cast<int>(piece)),
            narrow(random, static_cast<int>(rows)), narrow(random, width), narrow(random, height),
            narrow(random, random.pick({0, 1, 127, 128, 254, 255, 256, 256, 257, 300, -1, -200}))};
}

#ifndef LAMBO_GUEST_VANILLA
static bool port_history(const std::vector<uint8_t>& base) {
    for (int destination : {13, 14}) {
        auto memory = base;
        uint8_t* rdram = memory.data();
        // Clear the Back table and the screen 37 slot read by the old bug.
        // Leaving a port screen must not depend on any entry beyond screen 31.
        for (uint32_t i = 0; i <= 37; ++i) half(rdram, 0x80089a94u + i * 2, 0);
        half(rdram, kMenuScreen, 37);
        half(rdram, 0x80098564u, 1);
        for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x80098568u + i * 2, -1);
        half(rdram, 0x80098568u, 11);
        run(func_800383A8, memory, {static_cast<uint32_t>(destination)}, kNoResult);
        if (get_half(rdram, kMenuNext) != destination ||
            get_half(rdram, 0x80098564u) != 2 ||
            get_half(rdram, 0x80098568u) != 11 ||
            get_half(rdram, 0x80098568u + 2) != 37) return false;
    }
    // A ROM screen still follows its own table entry.
    auto memory = base;
    uint8_t* rdram = memory.data();
    for (uint32_t i = 0; i <= 37; ++i) half(rdram, 0x80089a94u + i * 2, 0);
    half(rdram, kMenuScreen, 11);
    half(rdram, 0x80098564u, 0);
    for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x80098568u + i * 2, -1);
    run(func_800383A8, memory, {13}, kNoResult);
    return get_half(rdram, kMenuNext) == 13 && get_half(rdram, 0x80098564u) == 0;
}
#endif

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
#define COMPARE(name) failed |= COMPARE_BODY(func_##name, base, 1500, &func_##name == &func_800383A8 ? change : screen, {});
    SCREENS(COMPARE)
    failed |= COMPARE_BODY(func_800454DC, base, 2000, picture, {});
#ifndef LAMBO_GUEST_VANILLA
    if (!port_history(base)) {
        std::cerr << "change_screen port history test failed\n";
        ++failed;
    }
#endif
    return failed;
}
