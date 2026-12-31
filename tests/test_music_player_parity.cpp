// USA sound startup and music control parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(80066C10) X(80066D48) X(80067328) X(80067428) X(800674C0) X(80067630) X(80067658) X(800676B4) X(80067720)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

// Setups are built on the guest stack, so their contents are recorded instead of
// their address, without the fields that the original leaves unset.
static std::vector<uint32_t> words(uint8_t* rdram, gpr at, std::initializer_list<int> offsets) {
    std::vector<uint32_t> values;
    for (int offset : offsets) values.push_back(low(MEM_W(offset, at)));
    return values;
}
static void service(const char* name, uint8_t* rdram, recomp_context* ctx, int count) {
    const uint32_t all[] = {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    record(name, rdram, std::vector<uint32_t>(all, all + count));
}
// The sound globals lie outside the harness's digest of visible state.
static void globals(uint8_t* rdram) {
    for (uint32_t a = 0x8008c1a0u; a < 0x8008c1b8u; a += 4) calls.back().arguments.push_back(get_word(rdram, a));
    for (uint32_t a = 0x8010e250u; a < 0x8010e320u; a += 4) calls.back().arguments.push_back(get_word(rdram, a));
}
#define SERVICE(symbol, count) \
    void symbol(uint8_t* rdram, recomp_context* ctx) { service(#symbol, rdram, ctx, count); globals(rdram); }

extern "C" {
SERVICE(func_80066EB4, 0)
SERVICE(func_80076870, 3)
SERVICE(func_80076EE4, 2)
SERVICE(func_80077124, 2)
SERVICE(func_80077390, 2)
SERVICE(func_80077430, 2)
SERVICE(func_800794E8, 3)
SERVICE(func_800791B8, 3)
SERVICE(func_800795C0, 4)
SERVICE(func_80079600, 2)
SERVICE(func_80079640, 2)
SERVICE(func_80079680, 2)
SERVICE(func_800796C0, 1)
SERVICE(func_800796F0, 1)
void func_80067770(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> all = {low(ctx->r4), low(ctx->r5), low(ctx->r7), MEM_BU(0x1c, ctx->r6)};
    for (uint32_t value : words(rdram, ctx->r6, {0, 4, 8, 0x10, 0x14, 0x18})) all.push_back(value);
    for (uint32_t value : words(rdram, address(stacked(rdram, ctx, 0x10)), {0, 4, 8})) all.push_back(value);
    record("audio thread", rdram, std::move(all));
}
void func_800768B0(uint8_t* rdram, recomp_context* ctx) {
    record("allocate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
    globals(rdram);
    ctx->r2 = address(0x800d0000u + reply(0x4000) * 16);
}
void func_80068390(uint8_t* rdram, recomp_context* ctx) {
    service("unpack", rdram, ctx, 3);
    globals(rdram);
    ctx->r2 = reply(0xa000);
}
void func_80077270(uint8_t* rdram, recomp_context* ctx) {
    service("new sound", rdram, ctx, 2);
    globals(rdram);
    // A full player answers -1; only the low half of any answer counts.
    ctx->r2 = reply(6) == 0 ? address(0xffffffffu) : reply(9) == 1 ? address(0x1ffffu) : address(reply(0x20000));
}
void func_800773B0(uint8_t* rdram, recomp_context* ctx) {
    service("sound state", rdram, ctx, 1);
    ctx->r2 = reply(3);
}
void func_80079720(uint8_t* rdram, recomp_context* ctx) {
    service("music state", rdram, ctx, 1);
    globals(rdram);
    ctx->r2 = reply(3);
}
// The host without a recording: the game's own volume.
void lambo_music(uint8_t*, recomp_context* ctx) { ctx->r2 = ctx->r5; }
void lambo_music_refresh(uint8_t*, recomp_context* ctx) { ctx->r2 = static_cast<gpr>(-1); }
void func_80078E14(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> all = {low(ctx->r4), MEM_BU(8, ctx->r5)};
    for (uint32_t value : words(rdram, ctx->r5, {0, 4, 0xc, 0x10, 0x14, 0x18})) all.push_back(value);
    record("music player", rdram, std::move(all));
    globals(rdram);
}
}

static uint32_t loudness(Random& random) {
    return random.chance(30) ? random.next() : static_cast<uint32_t>(random.between(-32768, 32767));
}

static void state(uint8_t* rdram, Random& random) {
    word(rdram, 0x8008c1a0u, random.chance(50) ? 0 : random.below(80));
    word(rdram, 0x8008c1a4u, random.below(2));
    word(rdram, 0x8008c1a8u, random.below(3));
    for (uint32_t a = 0x8008c1acu; a < 0x8008c1b8u; a += 4) word(rdram, a, 0x8010d000u + random.below(256) * 16);
    for (uint32_t i = 0; i < 88; ++i) half(rdram, 0x8010e270u + i * 2, random.chance(15) ? -1 : random.between(-9, 85));
    // Three files; the first two are banks: a table of instruments, each with its sounds.
    for (uint32_t file = 0; file < 3; ++file) {
        const uint32_t at = 0x80300000u + file * 0x1000;
        word(rdram, 0x8010e250u + file * 4, at);
        word(rdram, at + 4, at + 0x40 + random.below(4) * 16);
        for (uint32_t i = 0; i < 4; ++i) word(rdram, at + 0x4cu + i * 16, at + 0x100);
        half(rdram, at + 0x10e, random.chance(10) ? 0 : random.between(1, 86));
        for (uint32_t i = 0; i < 86; ++i) word(rdram, at + 0x110u + i * 4, random.next());
    }
}

// The sounds use a number, the volumes a halfword, the loads three addresses.
static std::vector<uint32_t> sound_and_echo(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {random.below(86), random.next()};
}
static std::vector<uint32_t> volume(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {loudness(random)};
}
static std::vector<uint32_t> addresses(uint8_t* rdram, Random& random, unsigned) {
    state(rdram, random);
    return {random.next(), random.next(), random.next(), random.next()};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80066C10, base, 500, addresses, {}) |
           COMPARE_BODY(func_80066D48, base, 1000, addresses, {}) |
           COMPARE_BODY(func_80067328, base, 1000, sound_and_echo, {}) |
           COMPARE_BODY(func_80067428, base, 1000, sound_and_echo, {}, 1, kInteger) |
           COMPARE_BODY(func_800674C0, base, 1000, addresses, {}) |
           COMPARE_BODY(func_80067630, base, 500, addresses, {}) |
           COMPARE_BODY(func_80067658, base, 1000, volume, {}) |
           COMPARE_BODY(func_800676B4, base, 1000, addresses, {}) |
           COMPARE_BODY(func_80067720, base, 1000, volume, {});
}
