// USA game state machine parity against its generated ROM oracle.
#include "race_core_parity.h"
#include "../guest/launch_request.h"
using namespace parity;

PARITY_BODY(func_800028D0);

constexpr uint32_t kState = 0x800ce6acu, kSong = 0x800a2be4u, kVolume = 0x800a2be0u;
static bool skip = false, overwrite_stack = false;

extern "C" {
#define SCREEN(name) void name(uint8_t* rdram, recomp_context*) { record(#name, rdram, {}); }
SCREEN(func_80009008)
SCREEN(func_80038520)
SCREEN(func_80038598)
SCREEN(func_80038794)
SCREEN(func_80038818)
SCREEN(func_80038BD8)
SCREEN(func_80038C88)
SCREEN(func_80038CD4)
SCREEN(func_80038D20)
SCREEN(func_80038D6C)
SCREEN(func_8004DCC0)
SCREEN(boot_pad_apply_calibration)
SCREEN(func_800030F8)
SCREEN(func_80006018)
SCREEN(func_800676B4)
#undef SCREEN
void func_800674C0(uint8_t* rdram, recomp_context* ctx) {
    record("load song", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    // The volume and the song are read again after the load. The arguments are
    // the same in every case of a state, so the volume decides what changes.
    const int volume = MEM_H(0, address(kVolume));
    if (volume % 4 == 3) {
        half(rdram, kSong, volume / 4 % 2);
        half(rdram, kVolume, 100 - volume);
    }
}
void func_80067658(uint8_t* rdram, recomp_context* ctx) {
    record("play song", rdram, {low(ctx->r4)});
    if (reply(4) == 0) half(rdram, 0x80098830, 0);
}
void func_80067720(uint8_t* rdram, recomp_context* ctx) { record("song volume", rdram, {low(ctx->r4)}); }
void lambo_car_card_draw(uint8_t* rdram) {
    record("car card", rdram, {});
    word(rdram, 0x800a39cc, static_cast<uint32_t>(MEM_W(0, address(0x800a39cc))) + 0x40);     // it draws
}
void lambo_car_card(uint8_t* rdram, recomp_context*) { lambo_car_card_draw(rdram); }
void func_80079680(uint8_t*, recomp_context*) { std::abort(); }      // never while the settings stay
void lambo_quick_restart(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_flow_seam(uint8_t*, recomp_context*) { std::abort(); }     // never without a restart
void lambo_music_refresh(uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(-1); }
void lambo_frame_begin(uint8_t*, recomp_context* ctx) { ctx->r2 = skip ? FRAME_SKIP : FRAME_RUN; }
void lambo_skip_copyright_screen(uint8_t*, recomp_context* ctx) { ctx->r2 = 0; }
void lambo_launch_option(uint8_t*, recomp_context*) { std::abort(); }      // never without a launch
void func_80008ECC(uint8_t*, recomp_context*) { std::abort(); }
void lambo_frame_run(uint8_t* rdram, recomp_context* ctx) {
    // A loaded save state replaces the whole stack, this body's frame included.
    if (overwrite_stack)
        for (uint32_t at = low(ctx->r29) - 0x200; at < kGuestStack + 0x20; at += 4) word(rdram, at, 0xdeadbeefu);
}
void lambo_frame_end(uint8_t* rdram, recomp_context*) { (void)rdram; }
}

static std::vector<uint32_t> update(uint8_t* rdram, Random& random, unsigned index) {
    half(rdram, 0x80098270u, 0);        // no queued frame: the port waits for them, the original does not
    half(rdram, kState, index % 19 < 18 ? static_cast<int>(index % 19) : random.between(-32768, 32767));
    word(rdram, 0x800a39cc, 0x80400000u + random.below(64) * 8);
    half(rdram, kSong, random.between(0, 1));
    half(rdram, kVolume, random.chance(20) ? 0 : random.between(0, 100));
    half(rdram, 0x80098830, random.between(-100, 100));
    half(rdram, 0x800ce6b4, random.between(0, 5));
    half(rdram, 0x800ce794, random.between(0, 5));
    half(rdram, 0x800a2d04, random.chance(20) ? 0 : random.between(-24, 24));
    half(rdram, 0x800a2d06, random.chance(33) ? random.between(-1, 3) : 0);
    half(rdram, 0x800a2d08, random.chance(33) ? random.between(245, 256) : random.chance(33) ? random.between(-1, 12)
                                                                                      : random.between(0, 255));
    return {};
}

#ifndef LAMBO_GUEST_VANILLA
// A skipped update does nothing, and a loaded save state cannot damage the
// caller's registers through this body's stack frame.
static bool host_can_replace_the_stack(const std::vector<uint8_t>& base) {
    for (const bool skipped : {false, true}) {
        std::vector<uint8_t> memory = base;
        half(memory.data(), kState, 6);
        word(memory.data(), 0x800a39cc, 0x80400000u);
        recomp_context ctx{};
        ctx.f_odd = &ctx.f0.u32h;
        gpr* const kept[] = {&ctx.r16, &ctx.r17, &ctx.r18, &ctx.r19, &ctx.r20, &ctx.r21, &ctx.r22, &ctx.r23, &ctx.r30};
        for (size_t i = 0; i < 9; ++i) *kept[i] = 0x1000 + i;
        ctx.r29 = address(kGuestStack);
        calls.clear();
        overwrite_stack = true;
        skip = skipped;
        func_800028D0(memory.data(), &ctx);
        overwrite_stack = skip = false;
        bool same = low(ctx.r29) == kGuestStack && calls.empty() == skipped;
        for (size_t i = 0; i < 9; ++i) same &= *kept[i] == 0x1000 + i;
        if (!same) {
            std::cerr << "the game update depends on its stack frame across lambo_frame_run()\n";
            return false;
        }
    }
    return true;
}

#endif

int main(int argc, char** argv) {
    const auto rom = read_rom(argc, argv);
    const auto base = base_image(rom);
#ifndef LAMBO_GUEST_VANILLA
    if (!host_can_replace_the_stack(base)) return 1;
#endif
    return COMPARE_BODY(func_800028D0, base, 8000, update, {});
}
