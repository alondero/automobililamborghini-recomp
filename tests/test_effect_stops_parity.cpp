// USA race silence parity against its generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80008E90);
PARITY_BODY(func_80008ECC);
PARITY_BODY(func_80009008);

constexpr uint32_t kPlaying = 0x80300000u;     // the stand-in's own bits, one for each sound

extern "C" {
void func_800676B4(uint8_t* rdram, recomp_context*) { record("stop song", rdram, {}); }
void func_800673A0(uint8_t* rdram, recomp_context* ctx) { record("stop sound", rdram, {low(ctx->r4)}); }
void func_80067428(uint8_t* rdram, recomp_context* ctx) {
    record("sound in use", rdram, {low(ctx->r4)});
    // Another set of sounds plays in every case.
    const uint32_t playing = static_cast<uint32_t>(get_word(rdram, kPlaying + (low(ctx->r4) & 96) / 8));
    ctx->r2 = address(playing >> (low(ctx->r4) & 31) & 1 ? (reply(2) ? 1 : 0xffff0000u) : 0);
}
void func_8006A8B4(uint8_t* rdram, recomp_context* ctx) {
    record("set motor", rdram, {low(ctx->r4), low(ctx->r5)});
    ctx->r2 = 0;
}
}

static std::vector<uint32_t> race(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, 0x800986d8, random.between(-20, 20));
    half(rdram, 0x800a2bf4, random.pick({0, 0, 1, -1, 30}));
    half(rdram, 0x800ce6ac, random.between(0, 40));
    for (uint32_t i = 0; i < 12; ++i) word(rdram, 0x800a3a28u + i * 4, random.next());
    for (uint32_t i = 0; i < 4; ++i) word(rdram, kPlaying + i * 4, random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80008E90, base, 500, race, {}) |
           COMPARE_BODY(func_80008ECC, base, 1000, race, {}) |
           COMPARE_BODY(func_80009008, base, 2000, race, {});
}
