// USA object spawner parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

extern "C" void func_80011F70(uint8_t*, recomp_context*);
extern "C" void func_80011F70_reference(uint8_t*, recomp_context*);

// Frees an object and its parts; the caller returns straight after it.
extern "C" void func_80011ADC(uint8_t* rdram, recomp_context* ctx) {
    record("free object", rdram, {low(ctx->r4)});
    ctx->r2 = address(0x1234);  // the caller's own result must win
}

constexpr uint32_t kModel = 0x80280000u, kRows = 0x80281000u;

static std::vector<uint32_t> configure(uint8_t* rdram, Random& random, unsigned index) {
    pattern_tables(rdram);
    for (uint32_t i = 0; i < 128; ++i)
        for (uint32_t j = 0; j < 0x40; j += 2) half(rdram, kParts + i * 0x40 + j, static_cast<int>(i * 131 + j * 7));
    // Free lists run through "previous"; both tails may be empty.
    const int first = random.between(0, 63), part = random.between(0, 127);
    half(rdram, 0x800a6728, first);
    half(rdram, 0x800a672a, random.chance(4) ? 0 : random.between(1, 64));
    half(rdram, 0x800a672c, random.chance(25) ? -1 : random.between(0, 127));
    half(rdram, 0x800a672e, part);
    half(rdram, 0x800a6730, random.pick({0, 1, 2, 3, 40, 128}));
    half(rdram, 0x800a5ee0, random.chance(30) ? -1 : random.between(0, 63));
    half(rdram, 0x800a5ee2, random.chance(30) ? -1 : random.between(0, 63));
    for (uint32_t i = 0; i < kVehicleCount; ++i) half(rdram, vehicle(i) + 6, random.between(0, 63));
    for (uint32_t i = 0; i < 128; ++i) half(rdram, kParts + i * 0x40 + 6, random.between(0, 127));
    // Parent chains of different lengths, none of which can loop.
    for (uint32_t i = 0; i < kVehicleCount; ++i)
        half(rdram, vehicle(i) + 0x5a, i < 40 && random.chance(60) ? static_cast<int>(i) + random.between(1, 20) : -1);
    half(rdram, 0x800b9810, random.between(0, 15));
    half(rdram, 0x800b9812, random.between(1, 16));
    word(rdram, 0x800b9814, kRows);
    for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x8091c004u + i * 8, random.between(-1, 15));
    for (uint32_t i = 0; i < 0x100; i += 4) word(rdram, kRows + i, random.next());
    const int parts = random.pick({1, 2, 4, 5});
    for (int i = 0; i < 6; ++i) {
        const uint32_t entry = kModel + static_cast<uint32_t>(i) * 0x20;
        for (uint32_t j = 0; j < 0x20; j += 4) word(rdram, entry + j, random.next());
        half(rdram, entry, i + 1 == parts ? -1 : random.between(0, 9));
    }
    half(rdram, 0x800ce6a4, static_cast<int>(1 + index % 4));
    const auto noisy = [&](int value) {  // only the low halfword carries these
        return (random.next() & 0xffff0000u) | (static_cast<uint32_t>(value) & 0xffffu);
    };
    const int flags = random.pick({0x601, 0xc01, 0x412, 0x40, 0x42, 0x02, 0x00}) | (random.chance(20) ? 0x8000 : 0);
    return {random.chance(20) ? 0u : kModel, noisy(flags), noisy(random.between(0, 20)), noisy(random.between(-2, 20)),
            random.next(), noisy(random.chance(35) ? -1 : random.between(0, 63)),
            bits(random.range(-90000, 90000)), bits(random.range(-900, 900)), bits(random.range(-90000, 90000)),
            static_cast<uint32_t>(random.between(-720, 720)), static_cast<uint32_t>(random.between(-720, 720)),
            static_cast<uint32_t>(random.between(-720, 720))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return compare("object spawner", func_80011F70, func_80011F70_reference, base, 8000, configure,
                   // The chain walk is entered only with a linked object.
                   {0x800117d4u + 1u}, 1, true);
}
