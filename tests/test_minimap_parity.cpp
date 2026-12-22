// USA minimap parity against its generated ROM oracle.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_80054FFC);

constexpr uint32_t kPercent = 0x80500000u, kWaypoints = 0x80510000u;   // outside the game's data

extern "C" {
double lambo_wdc_map_factor(uint8_t* rdram) { return get_word(rdram, kPercent) / 100.0; }
void lambo_get_map_percent(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = get_word(rdram, kPercent); }
void func_80037F5C(uint8_t* rdram, recomp_context* ctx) {
    record("angle", rdram, {bits(ctx->f12.fl), bits(ctx->f14.fl)});
    ctx->f0.fl = static_cast<float>(reply(36000)) / 100.0f;
}
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    record("rotate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    fill_matrix(rdram, low(ctx->r4));
}
void func_800751E4(uint8_t* rdram, recomp_context* ctx) {
    record("scale", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    fill_matrix(rdram, low(ctx->r4));
}
}

static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const int field = random.chance(20) ? random.between(0, 16) : random.between(1, 6);
    half(rdram, 0x800ce7ac, field);
    half(rdram, 0x800ce794, random.between(0, 5));
    half(rdram, 0x8008c184, random.between(0, 1));
    half(rdram, 0x800986b8, random.between(0, 40));
    word(rdram, 0x800a39cc, 0x80400000u);
    word(rdram, 0x800bf1c8, kWaypoints);
    word(rdram, kPercent, static_cast<uint32_t>(random.pick({100, 100, 85, 37, 160})));
    for (int channel = 1; channel <= 16; ++channel) {
        half(rdram, kBodyMap + channel * 2, 17 - channel);
        half(rdram, vehicle(17 - channel) + 0x0e, channel);
        half(rdram, racer(channel) + 4, random.between(1, 4));
        const uint32_t point = random.below(200);
        half(rdram, racer(channel) + 0x0e, static_cast<int>(point));
        floating(rdram, kWaypoints + point * 16, random.range(-1500.0f, 1500.0f));
        floating(rdram, kWaypoints + point * 16 + 4, random.range(-1500.0f, 1500.0f));
    }
    const float turn = random.range(-3.1f, 3.1f);
    float_arguments = {random.range(20.0f, 300.0f), random.range(20.0f, 220.0f)};
    const uint32_t shadow = (random.next() << 16) | (random.chance(50) ? random.below(3) : 0);
    return {bits(0.0f), bits(0.0f), bits(std::sin(turn)), bits(std::cos(turn)), bits(random.range(0.3f, 1.2f)), shadow};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80054FFC, base, 4000, frame, {});
}
