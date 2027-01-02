// USA sky parity against its generated ROM oracle.
#include "emitter_stubs.h"
#include "race_seam_stubs.h"
#include "retail_course.h"
using namespace parity;

PARITY_BODY(func_800102D8);

extern "C" {
void func_80037F5C(uint8_t* rdram, recomp_context* ctx) {
    record("angle", rdram, {bits(ctx->f12.fl), bits(ctx->f14.fl)});
    // Values below 0 or above 360 also reach the original's wrapping loops.
    static const float edges[] = {0.0f, 360.0f, 45.0f, 90.0f, 450.0f};
    const uint32_t choice = reply(20);
    ctx->f0.fl = choice < 5 ? edges[choice] : static_cast<float>(reply(36000)) / 100.0f;
}
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    fill_matrix(rdram, low(ctx->r4));
}
// Requests that only race setup makes.
void lambo_field_grid_begin(uint8_t*) { std::abort(); }
void lambo_field_grid_end(uint8_t*) { std::abort(); }
int lambo_field_start_record(uint8_t*, int, int) { std::abort(); }
}

static std::vector<uint32_t> view(uint8_t* rdram, Random& random, unsigned) {
    constexpr uint32_t track = 0x80500000u;
    pattern_tables(rdram);
    const int port = random.between(1, 4), circuit = random.between(0, 5);
    half(rdram, 0x800ce6a6, port);
    half(rdram, 0x800ce794, circuit);
    floating(rdram, 0x80900c00 + port * 4, random.range(-1.0f, 1.0f));
    floating(rdram, 0x80900d00 + port * 4, random.range(-1.0f, 1.0f));
    floating(rdram, 0x800a2f90, random.range(-100.0f, 200.0f));
    floating(rdram, 0x800a2f98, random.range(-30.0f, 30.0f));
    word(rdram, 0x800a39cc, 0x80400000u);
    half(rdram, 0x800986b8, random.between(0, 40));
    word(rdram, 0x80098238, track);
    for (uint32_t row = 0; row < 2; ++row) {
        half(rdram, 0x80089054 + circuit * 4 + row * 2, static_cast<int>(random.next() & 0xffff));
        for (uint32_t tile = 0; tile < 8; ++tile)
            word(rdram, track + 0x254 + row * 32 + tile * 4, 0x80300000u + (row * 8 + tile) * 0x1000);
    }
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_800102D8, base, 3000, view, {});
}
