// USA place, speed and gear readout parity against generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_800583B8);
PARITY_BODY(func_80058614);
PARITY_BODY(func_80058770);

constexpr uint32_t kText = 0x801797e0u;

// The host text the generated body used for larger fields, frozen as it was
// before guest/race_readouts.c took it over.
extern "C" void lambo_field_rank_text(uint8_t* rdram, int rank, int) {
    char text[16];
    std::snprintf(text, sizeof(text), "%d/%d", rank, get_half(rdram, 0x800ce7ac));
    uint32_t i = 0;
    do byte(rdram, kText + i, text[i]);
    while (text[i++] != 0);
}
extern "C" {
void func_8004CCB4(uint8_t* rdram, recomp_context* ctx) {
    record("text", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}
void func_8004D468(uint8_t* rdram, recomp_context* ctx) {
    record("large text", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
}
void func_8004DB08(uint8_t* rdram, recomp_context* ctx) {
    record("digits", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    word(rdram, kText, 0x30303000u + reply(10));
}
}

static std::vector<uint32_t> readout(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    const int channel = random.between(1, 4);
    const uint32_t car = random.below(kVehicleCount);
    half(rdram, kBodyMap + static_cast<uint32_t>(channel) * 2, static_cast<int>(car));
    word(rdram, vehicle(car) + 0x90, static_cast<uint32_t>(random.between(0, 420)));
    half(rdram, vehicle(car) + 0xa8, random.between(0, 7));
    half(rdram, 0x800ce802u, random.between(0, 1));
    half(rdram, 0x800ce7acu, random.between(1, 16));
    word(rdram, 0x800a39ccu, 0x80700000u);
    const auto noisy = [&](int value) {
        return (random.next() & 0xffff0000u) | (static_cast<uint32_t>(value) & 0xffffu);
    };
    return {noisy(channel), noisy(random.between(-20, 320)), noisy(random.between(-20, 240))};
}
static std::vector<uint32_t> place(uint8_t* rdram, Random& random, unsigned step) {
    auto arguments = readout(rdram, random, step);
    arguments[0] = (random.next() & 0xffff0000u) | static_cast<uint32_t>(random.between(0, 16));
    return arguments;
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_800583B8, base, 1000, place, {}) ||
           COMPARE_BODY(func_80058614, base, 1000, readout, {}) ||
           COMPARE_BODY(func_80058770, base, 2000, readout, {});
}
