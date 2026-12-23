// USA waving cloth parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80045BDC);

// Both services only do arithmetic, and there are thousands of calls in one
// draw, so a call records its argument without the race state.
static void pure(const char* name, recomp_context* ctx, float (*f)(float)) {
    calls.push_back({name, 0, {ctx->f12.u32l}});
    ctx->f0.fl = f(ctx->f12.fl);
}
extern "C" {
void func_80075720(uint8_t*, recomp_context* ctx) { pure("square root", ctx, std::sqrt); }
void func_80075730(uint8_t*, recomp_context* ctx) { pure("sine", ctx, std::sin); }
}

constexpr unsigned kFrames = 8;     // draws of one cloth in a row

static std::vector<uint32_t> cloth(uint8_t* rdram, Random& random, unsigned index) {
    static std::vector<uint32_t> arguments;
    word(rdram, 0x800a39cc, 0x80400000u + random.below(64) * 8);
    half(rdram, 0x8008c184, random.between(0, 1));
    half(rdram, 0x800a2d0a, random.pick({0, 1, 1, 1, -1}));
    if (index % kFrames != 0) return arguments;
    // The wave state starts at any point of its range, or a little outside it.
    static constexpr struct { uint32_t at; float low, high, step; } state[] = {
        {0x80089ae0, 25.0f, 50.4f, 0}, {0x80089ae4, 11.5f, 20.5f, 0}, {0x80089ae8, 3.5f, 12.5f, 0},
        {0x80089afc, -365.0f, -155.0f, 0}, {0x80089b00, -200.0f, 200.0f, 0}, {0x80089b04, -205.0f, -75.0f, 0},
        {0x80089b08, -200.0f, 200.0f, 0}, {0x80089aec, 0, 0, 0.5f}, {0x80089af0, 0, 0, 0.5f},
        {0x80089af4, 0, 0, 4.0f}, {0x80089af8, 0, 0, 4.0f}};
    for (const auto& s : state)
        floating(rdram, s.at, s.step != 0 ? random.range(-s.step, s.step) : random.range(s.low, s.high));
    for (uint32_t i = 0; i < 0x2000; i += 4) floating(rdram, 0x801777d0u + i, random.range(-160.0f, 160.0f));
    // With one spare line each way, the knots fill at most 256 places.
    const int columns = random.between(1, 19), rows = random.between(1, std::min(15, 256 / (columns + 1) - 1));
    const uint32_t noise = random.next() << 16;     // the callers' upper halves mean nothing
    arguments = {0x80150000u + random.below(256) * 8, 0x80140000u + random.below(256) * 8,
                 static_cast<uint32_t>(columns), static_cast<uint32_t>(rows),
                 static_cast<uint32_t>(random.between(4, 40)), static_cast<uint32_t>(random.between(4, 40)),
                 noise | static_cast<uint32_t>(random.between(8, 320)), noise | static_cast<uint32_t>(random.between(8, 240)),
                 noise | static_cast<uint32_t>(random.between(1, 64)), noise | static_cast<uint32_t>(random.between(1, 32)),
                 noise | static_cast<uint32_t>(random.pick({0, 1}))};
    return arguments;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80045BDC, base, 250, cloth, {
        // A cloth without knots; the callers pass fixed sizes.
        0x800452a1, 0x800452b1, 0x8004553d, 0x80045d65, 0x80045e41, 0x80045f01, 0x80045f15,
        // A normal or alpha of 2^31 or more in the unsigned conversions.
        0x80046228, 0x8004625c, 0x8004625d, 0x800462c4, 0x800462f8, 0x800462f9, 0x80046360, 0x80046394,
        0x80046395, 0x80046424, 0x80046458, 0x80046459, 0x80046520, 0x80046554, 0x80046555, 0x800465bc,
        0x800465f0, 0x800465f1, 0x80046658, 0x8004668c, 0x8004668d, 0x80046720, 0x80046754, 0x80046755,
        0x8004684c, 0x80046880, 0x80046881, 0x800468f4, 0x80046928, 0x80046929, 0x8004699c, 0x800469d0,
        0x800469d1, 0x80046a74, 0x80046aa8, 0x80046aa9, 0x80046ba0, 0x80046bd4, 0x80046bd5, 0x80046c48,
        0x80046c7c, 0x80046c7d, 0x80046cf0, 0x80046d24, 0x80046d25, 0x80046dc4, 0x80046df8, 0x80046df9,
        // A normal that points away from the viewer: knots never pass each other.
        0x800463bd, 0x80046481, 0x800466b5, 0x8004677d, 0x800469f9, 0x80046ad1, 0x80046d4d, 0x80046e21}, kFrames);
}
