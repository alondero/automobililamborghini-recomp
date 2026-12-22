// USA circuit selector parity against the generated ROM oracles.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_8003E998);
PARITY_BODY(func_8003EA34);
PARITY_BODY(func_80044E2C);

constexpr uint32_t kCircuit = 0x800ce6c0u, kPlayers = 0x800ce6a4u;

// Where the host puts the selection before the step; negative leaves it.
static int host_circuit = -1;

extern "C" {
// The host may move the selection before the usual step.
void lambo_wdc_scroll(uint8_t* rdram, int step) {
    record("course step", rdram, {static_cast<uint32_t>(step)});
    if (host_circuit >= 0) half(rdram, kCircuit, host_circuit);
}
void lambo_course_step(uint8_t* rdram, recomp_context* ctx) { lambo_wdc_scroll(rdram, static_cast<int32_t>(ctx->r4)); }
void lambo_wdc_draw_name(uint8_t* rdram, recomp_context* ctx) { record("course name", rdram, {low(ctx->r4)}); }

static void matrix_service(const char* name, uint8_t* rdram, recomp_context* ctx, bool stack_word) {
    record(name, rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stack_word ? stacked(rdram, ctx, 0x10) : 0});
    fill_matrix(rdram, low(ctx->r4));
}
void func_80076024(uint8_t* rdram, recomp_context* ctx) { matrix_service("rotate", rdram, ctx, true); }
void func_800751E4(uint8_t* rdram, recomp_context* ctx) { matrix_service("scale", rdram, ctx, false); }
}

static std::vector<uint32_t> menu(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, kCircuit, random.between(-1, 7));
    half(rdram, kPlayers, random.between(1, 4));
    host_circuit = random.between(-6, 5);
    return {};
}

static std::vector<uint32_t> picture(uint8_t* rdram, Random& random, unsigned) {
    word(rdram, 0x800a39cc, 0x80300000u + random.below(0x400) * 8);
    half(rdram, 0x800986b8, random.between(0, 900));
    half(rdram, 0x80098590, random.chance(30) ? random.between(126, 130) : random.between(-300, 300));
    for (uint32_t i = 0; i < 6; ++i) word(rdram, 0x801265b0 + i * 4, random.next());
    return {static_cast<uint32_t>(random.between(0, 5)), static_cast<uint32_t>(random.between(-100, 420)),
            static_cast<uint32_t>(random.between(-100, 340)), bits(random.range(0.1f, 2.0f)), bits(random.range(-400.0f, 400.0f))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8003E998, base, 4000, menu, {}) || COMPARE_BODY(func_8003EA34, base, 4000, menu, {}) ||
           COMPARE_BODY(func_80044E2C, base, 4000, picture, {});
}
