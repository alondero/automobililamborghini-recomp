// USA name entry and best-race record parity against their generated ROM oracles.
#include "menu_seam_stubs.h"
using namespace parity;

PARITY_BODY(func_800400EC);
PARITY_BODY(func_800401F0);
PARITY_BODY(func_80041538);

static int pak_automatic;

extern "C" {
void lambo_is_pak_automatic(uint8_t*, recomp_context* ctx) { ctx->r2 = pak_automatic; }
void func_800383A8(uint8_t* rdram, recomp_context* ctx) { record("screen", rdram, {low(ctx->r4)}); }
void func_80050274(uint8_t* rdram, recomp_context*) { record("leave results", rdram, {}); }
}

static std::vector<uint32_t> name_done(uint8_t* rdram, Random& random, unsigned) {
    half(rdram, 0x800ce6a4, random.between(1, 4));
    half(rdram, 0x800ce6a6, random.between(1, 4));
    byte(rdram, 0x800a39d8, random.between(0, 255));
    for (uint32_t i = 0; i < 4; ++i) word(rdram, 0x80110f08u + i * 4, random.chance(70) ? 1 : 0);
    return {};
}

static void race_time(uint8_t* rdram, uint32_t a, Random& random, int minutes) {
    half(rdram, a, random.between(-9, 9));
    half(rdram, a + 2, minutes);
    half(rdram, a + 4, random.between(0, 59));
    half(rdram, a + 6, random.between(0, 59));
}

static void records(uint8_t* rdram, Random& random) {
    half(rdram, 0x800ce79c, random.between(0, 1));
    for (uint32_t a = 0x800a4160u; a < 0x800a4870u; a += 4) word(rdram, a, random.next());
    for (uint32_t table : {0x800a453au, 0x800a45a8u})
        for (uint32_t place = 0; place < 5; ++place)
            race_time(rdram, table + place * 8, random, random.between(0, 2) + static_cast<int>(place));
    for (uint32_t player = 0; player < 4; ++player)
        race_time(rdram, 0x80098e60u + player * 8, random, random.pick({-1, 0, 1, 2, 3, 4, 5, 6, 9, 59, 60, 61}));
    half(rdram, 0x800a3a58, 0);
}

static std::vector<uint32_t> record_entry(uint8_t* rdram, Random& random, unsigned) {
    records(rdram, random);
    return {static_cast<uint32_t>(random.between(0, 3)) | (random.chance(20) ? 0x7fff0000u : 0u)};
}

static std::vector<uint32_t> standings_done(uint8_t* rdram, Random& random, unsigned) {
    records(rdram, random);
    half(rdram, 0x800ce6a4, random.pick({0, 1, 1, 2, 2, 3, 4}));
    half(rdram, 0x800ce6b6, 6);
    half(rdram, 0x800ce6ba, random.pick({1, 5, 6, 6, 6, 6, 7}));
    half(rdram, 0x800ce6b8, random.chance(20));
    for (uint32_t i = 0; i < 17; ++i) half(rdram, 0x80901300u + i * 2, random.chance(8) ? 1 : random.between(2, 16));
    // The places of an earlier race, which the original can read again.
    half(rdram, 0x800987a0, random.between(-1, 4));
    half(rdram, 0x800987e0, random.between(-1, 4));
    half(rdram, 0x800a3a28, 1);
    return {};
}

#ifndef LAMBO_GUEST_VANILLA
// The port's automatic Pak flow hides the Rumble Pak insertion notice.
static bool name_entry_skips_rumble_notice(const std::vector<uint8_t>& base) {
    for (int automatic = 0; automatic < 2; ++automatic) {
        std::vector<uint8_t> memory = base;
        uint8_t* rdram = memory.data();
        half(rdram, 0x800ce6a4, 1);
        half(rdram, 0x800ce6a6, 1);
        byte(rdram, 0x800a39d8, 1);
        for (uint32_t port = 0; port < 4; ++port) word(rdram, 0x80110f08u + port * 4, 0);
        half(rdram, 0x800985f4, 0);
        pak_automatic = automatic;
        run(func_800400EC, memory, {}, kNoResult);
        int last_screen = 0;
        for (const Call& call : calls)
            if (call.service == "screen") last_screen = static_cast<int32_t>(call.arguments[0]);
        const int message = get_half(rdram, 0x800985f4);
        if (automatic ? last_screen != -7 || message != 0 : last_screen != 31 || message != 31) {
            std::cerr << "name entry automatic=" << automatic << " screen=" << last_screen
                      << " message=" << message << '\n';
            pak_automatic = 0;
            return false;
        }
    }
    pak_automatic = 0;
    return true;
}
#endif

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
#ifndef LAMBO_GUEST_VANILLA
    if (!name_entry_skips_rumble_notice(base)) return 1;
#endif
    return COMPARE_BODY(func_800400EC, base, 1000, name_done, {}) |
           COMPARE_BODY(func_800401F0, base, 4000, record_entry, {}, 1, true) |
           COMPARE_BODY(func_80041538, base, 4000, standings_done, {});
}
