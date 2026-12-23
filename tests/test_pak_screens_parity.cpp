// USA Controller Pak screen parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8004DCC0);
PARITY_BODY(func_8004DDE8);

#define ARGUMENTS low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)
extern "C" {
void func_80038498(uint8_t* rdram, recomp_context*) { record("reset", rdram, {}); }
void func_80008E08(uint8_t* rdram, recomp_context* ctx) {
    record("load", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
void func_8003CD84(uint8_t* rdram, recomp_context*) { record("open screen", rdram, {}); }
void func_800486D8(uint8_t* rdram, recomp_context*) { record("panel", rdram, {}); }
void func_80049024(uint8_t* rdram, recomp_context* ctx) { record("plain area", rdram, {ARGUMENTS}); }
void func_80049894(uint8_t* rdram, recomp_context* ctx) { record("sunken area", rdram, {ARGUMENTS}); }
void func_80042270(uint8_t* rdram, recomp_context*) {
    record("items", rdram, {static_cast<uint32_t>(get_word(rdram, 0x800985f0u))});
    // A press can move the list or open another screen before the text is drawn.
    if (reply(8) == 0) half(rdram, 0x800985f0u, static_cast<int>(reply(16)));
    if (reply(23) == 0) half(rdram, 0x80098562u, 1);
}
void func_8004D468(uint8_t* rdram, recomp_context* ctx) {
    record("text", rdram, {ARGUMENTS});
    word(rdram, 0x800a39ccu, static_cast<uint32_t>(get_word(rdram, 0x800a39ccu)) + 8 * (1 + reply(5)));
}
void func_8004DB08(uint8_t* rdram, recomp_context* ctx) {
    record("number", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    byte(rdram, 0x801797e0u, static_cast<int>('0' + reply(10)));
    byte(rdram, 0x801797e1u, 0);
}
}

static std::vector<uint32_t> pak(uint8_t* rdram, Random& random, unsigned) {
    word(rdram, 0x800a39ccu, 0x80400000u + 8 * random.below(64));
    for (uint32_t a = 0x80098560u; a < 0x800985c0u; a += 2) half(rdram, a, static_cast<int>(random.next()));
    for (uint32_t a : {0x800986d8u, 0x80098730u, 0x8009873eu, 0x801ea1c2u, 0x800a2d04u, 0x800a2d06u, 0x800a2d08u,
                       0x800a3a08u, 0x800a3a0au, 0x800a3a0cu, 0x800a3a0eu})
        half(rdram, a, static_cast<int>(random.next()));
    const int screen = random.pick({18, 18, 19, 20, 30, 31, 29, 32});
    half(rdram, 0x80098560u, screen);
    half(rdram, 0x80098562u, random.chance(94) ? screen : random.between(0, 33));
    half(rdram, 0x80098590u, random.chance(90) ? random.between(201, 255) : random.pick({0, 199, 200, 201, -5}));
    half(rdram, 0x800985f0u, random.chance(90) ? random.between(0, 15) : random.between(8, 20));
    half(rdram, 0x800985f2u, random.chance(40) ? 0 : random.pick({1, 1, 2, 3, 4, 5, 6, 7, -1}));
    const int messages[] = {2, 19, 21, 25, 31, 1, 4, 16, 18, 27, 32, 33, 34};
    half(rdram, 0x800985f4u, random.chance(45) ? 0 : random.pick(messages));
    word(rdram, 0x80110f48u, static_cast<uint32_t>(random.pick({0, 1, 2, 3, 0, 1, 2, 3, -1})));
    word(rdram, 0x800a3a2cu, static_cast<uint32_t>(random.pick({0, 0, 0, 0, 0, 0, -1, -2, 10})));
    word(rdram, 0x80111048u, random.below(17));
    word(rdram, 0x8011104cu, random.chance(90) ? random.below(124) * 256 : random.next());
    // Names and extensions of any length that fits, empty ones too.
    for (uint32_t note = 0; note < 24; ++note) {
        const uint32_t record = 0x80111850u + note * 0x38;
        for (uint32_t i = 0; i < 0x38; ++i) byte(rdram, record + i, 'A' + static_cast<int>(random.below(26)));
        byte(rdram, record + random.below(17), 0);
        byte(rdram, record + 16, 0);
        byte(rdram, record + 0x11 + random.below(5), 0);
        word(rdram, record + 0x2c, random.chance(90) ? random.between(1, 123) * 256u : random.next());
    }
    return {};
}

int main(int argc, char** argv) {
    const auto rom = read_rom(argc, argv);
    auto base = base_image(rom);
    load(base.data(), 0x801e9eb0u, &rom[0x149610], 0xfb70);
    int failed = 0;
    failed |= COMPARE_BODY(func_8004DCC0, base, 500, pak, {});
    failed |= COMPARE_BODY(func_8004DDE8, base, 6000, pak, {});
    return failed;
}
