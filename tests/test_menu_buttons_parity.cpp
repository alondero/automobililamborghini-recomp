// USA menu button parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define BUTTONS(X) X(8003E680) X(8003E698) X(8003E6D0) X(8003E704) X(8003E738) X(8003E778) X(8003E7B8) X(8003E7E0) \
    X(8003E874) X(8003E8A8) X(8003E8DC) X(8003E910) X(8003E940) X(8003EAD0) X(8003EB1C) X(8003EB68) X(8003EB98) \
    X(8003EBCC) X(8003EC1C) X(8003EC58) X(8003ECD4) X(8003ED50) X(8003EDD0) X(8003EE50) X(8003EE90) X(8003EED0) \
    X(8003F138) X(8003F304) X(8003F3DC) X(8003F6CC) X(8003F778) X(8003F7A0) X(8003F7C8) X(8003F7F0) X(8003F8A4) \
    X(8003F944) X(8003F9DC) X(8003FA78) X(8003FB34) X(8003FBE4) X(8003FC50) X(8003FCB0) X(8003FD40) X(8003FD74) \
    X(8003FE98) X(8003FFC0) X(80040048) X(800414C0) X(8004177C) X(800419E0) X(80041BB4) X(80041BE4)
#define DECLARE(name) PARITY_BODY(func_##name);
BUTTONS(DECLARE)

extern "C" {
void func_800383A8(uint8_t* rdram, recomp_context* ctx) { record("screen", rdram, {low(ctx->r4)}); }
void func_80050274(uint8_t* rdram, recomp_context*) { record("leave", rdram, {}); }
void func_80067720(uint8_t* rdram, recomp_context* ctx) { record("music volume", rdram, {low(ctx->r4)}); }
void func_80066F84(uint8_t* rdram, recomp_context* ctx) { sound(rdram, ctx); }
static void rank(const char* name, uint8_t* rdram, recomp_context* ctx) {
    // The seed of this case, so the rank varies between cases.
    record(name, rdram, {low(ctx->r4), static_cast<uint32_t>(get_word(rdram, 0x80301100u))});
    ctx->r2 = static_cast<gpr>(static_cast<int>(reply(8)) - 3);
}
void func_80040868(uint8_t* rdram, recomp_context* ctx) { rank("file time", rdram, ctx); }
void func_800401F0(uint8_t* rdram, recomp_context* ctx) { rank("file race", rdram, ctx); }
}

static std::vector<uint32_t> menu(uint8_t* rdram, Random& random, unsigned) {
    const auto set = [&](uint32_t address, int from, int to) { half(rdram, address, random.between(from, to)); };
    word(rdram, 0x80098588u, 0x80300000u);
    set(0x8009858cu, 0, 11);
    for (uint32_t i = 0; i < 12; ++i) word(rdram, 0x80300008u + i * 32, 0x80301000u + i * 2);
    for (uint32_t i = 0; i < 16; ++i) half(rdram, 0x80301000u + i * 2, static_cast<int>(random.next()));
    for (uint32_t a = 0x80098562u; a < 0x80098580u; a += 2) half(rdram, a, static_cast<int>(random.next()));
    set(0x80098564u, 0, 5);
    for (uint32_t a = 0x8009858eu; a < 0x8009859cu; a += 2) half(rdram, a, static_cast<int>(random.next()));
    set(0x800985bcu, 0, 12);
    set(0x800985d8u, 0, 29);
    for (uint32_t i = 0; i < 5; ++i) set(0x800985e0u + i * 2, 0, 180);
    for (uint32_t a : {0x80098830u, 0x800987a0u, 0x800987e0u, 0x800986d8u, 0x800986e8u, 0x800986f8u})
        half(rdram, a, static_cast<int>(random.next()));
    if (random.chance(80)) set(0x800987e0u, -1, 4);
    set(0x800a2be0u, 0, 100);
    set(0x800a2be2u, 0, 100);
    set(0x800a2be4u, 0, 9);
    set(0x800a3a28u, 0, 3);
    set(0x800a3a58u, 0, 1);
    half(rdram, 0x800a4170u, static_cast<int>(random.next()));
    set(0x80089a90u, 0, 3);
    byte(rdram, 0x800a39d8u, static_cast<int>(random.below(256)));
    for (uint32_t i = 0; i < 4; ++i) {
        set(0x800a3a10u + i * 2, 1, 2);
        set(0x800a3a18u + i * 2, 0, 1);
    }
    for (uint32_t a : {0x801eaba2u, 0x801eabfau, 0x801eac02u}) half(rdram, a, static_cast<int>(random.next()));
    set(0x800ce6a4u, 1, 4);
    set(0x800ce6a6u, 1, 4);
    set(0x800ce6b4u, 0, 4);
    set(0x800ce6b6u, 3, 12);
    set(0x800ce6b8u, 0, 1);
    half(rdram, 0x800ce6bau, random.between(1, get_half(rdram, 0x800ce6b6u)));
    for (uint32_t i = 0; i < 16; ++i) {
        set(0x800ce6c0u + i * 2, 0, 5);
        half(rdram, 0x800ce6e0u + i * 2, 3 * random.between(1, 10));
        set(0x800ce700u + i * 2, 0, 1);
        set(0x800ce720u + i * 2, 0, 1);
    }
    set(0x800ce794u, 0, 5);
    set(0x800ce79cu, 0, 1);
    for (uint32_t i = 0; i < 80; ++i) byte(rdram, 0x800a4810u + i, static_cast<int>(random.below(256)));
    word(rdram, 0x80301100u, random.next());
    return {};
}
// The editor's buttons only see a round from 1 to the last. One past the end
// makes the removal loop run no pass.
static std::vector<uint32_t> removal(uint8_t* rdram, Random& random, unsigned index) {
    menu(rdram, random, index);
    if (random.chance(10)) half(rdram, 0x800ce6bau, 13);
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
#define COMPARE(name) failed |= COMPARE_BODY(func_##name, base, 1500, &func_##name == &func_8003F138 ? removal : menu, {});
    BUTTONS(COMPARE)
    return failed;
}
