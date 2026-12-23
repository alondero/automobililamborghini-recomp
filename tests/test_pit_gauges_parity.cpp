// USA pit gauge parity against generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8006EC64);
PARITY_BODY(func_8006FC68);
PARITY_BODY(func_800717E0);

static uint32_t with_player(Random& random) { return (random.next() & 0xffffff00u) | random.below(2); }

static void state(uint8_t* rdram, Random& random) {
    word(rdram, 0x800a39ccu, 0x80700000u);
    for (uint32_t i = 0; i < 2; ++i) {
        const auto set = [&](uint32_t address, int v) { word(rdram, address + i * 4, static_cast<uint32_t>(v)); };
        set(0x8020fba0u, random.chance(90) ? random.between(-3, 19) : static_cast<int>(random.next()));
        set(0x80229ca8u, random.chance(90) ? random.between(-5, 50) : static_cast<int>(random.next()));
        set(0x8020fc9cu, random.chance(90) ? random.between(-5, 50) : static_cast<int>(random.next()));
        set(0x8020fca4u, random.chance(90) ? random.between(-100, 3100) : static_cast<int>(random.next()));
        half(rdram, 0x80229cb0u + i * 2, random.between(-1, 11));
        byte(rdram, 0x8020fbc8u + i, random.between(0, 4));
        for (uint32_t address : {0x8020fb18u, 0x8020fb20u, 0x8020fb28u, 0x8020fb30u}) set(address, random.between(0, 300));
        for (uint32_t tire = 0; tire < 4; ++tire) {
            byte(rdram, 0x8020fb38u + i * 4 + tire, random.pick({0, 0, 1, 255}));
            byte(rdram, 0x8020fb40u + i * 4 + tire, random.chance(80) ? random.between(0, 47) : random.between(-128, 127));
        }
    }
    for (uint32_t i = 0; i < 5; ++i) byte(rdram, 0x8020fbc0u + i, random.chance(90) ? random.between(0, 4) : random.between(-128, 127));
    half(rdram, 0x800ce6a4u, random.chance(40) ? 1 : random.pick({0, 2, 4, 257}));
    half(rdram, 0x800ce7bcu, random.pick({0, 1, -1, 0}));
    half(rdram, 0x80098830u, static_cast<int>(random.next()));
}
static std::vector<uint32_t> gauge(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    const auto place = [&] { return random.chance(80) ? static_cast<uint32_t>(random.between(-70, 330)) : random.next(); };
    const uint32_t player = with_player(random), x = place(), y = place();
    return {player, x, y};
}
static std::vector<uint32_t> stage(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {with_player(random)};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8006EC64, base, 4000, gauge, {}) ||
           COMPARE_BODY(func_8006FC68, base, 4000, gauge, {}) ||
           COMPARE_BODY(func_800717E0, base, 4000, stage, {});
}
