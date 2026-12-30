// USA menu screen setup parity against its generated ROM oracle.
#include "menu_seam_stubs.h"
using namespace parity;

PARITY_BODY(func_8003CD84);

static int automatic_prompt_answer;

extern "C" {
// The reverse-track cheat. The guest asks only while the tracks are not earned,
// so the question itself is not part of the ordered record.
int reverse_tracks_open;
void lambo_get_reverse_tracks(uint8_t*, recomp_context* ctx) { ctx->r2 = reverse_tracks_open; }
void answer_automatic_prompt(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = automatic_prompt_answer;
    if (automatic_prompt_answer) {
        half(rdram, 0x80098562u, 1);
        half(rdram, 0x800985f2u, 0);
    }
}

void func_80011710(uint8_t* rdram, recomp_context*) { record("empty pools", rdram, {}); }
void func_80013328(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint32_t> arguments = {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    for (int offset = 0x10; offset <= 0x30; offset += 4) arguments.push_back(stacked(rdram, ctx, offset));
    record("spawn car", rdram, std::move(arguments));
    half(rdram, 0x800b6782, static_cast<int>(reply(64)));
}
void func_80054BCC(uint8_t* rdram, recomp_context* ctx) { record("championship time", rdram, {low(ctx->r4)}); }
}

constexpr uint32_t kTimes = 0x80098cb0u;

static std::vector<uint32_t> screen(uint8_t* rdram, Random& random, unsigned index) {
    pattern_tables(rdram);
    reverse_tracks_open = random.chance(30);
    // Every screen in turn; the last three have no case.
    const int screens[] = {0, -1, 32};
#ifndef LAMBO_GUEST_VANILLA
    // The port gives the Arcade series screen (11) a taller panel.
    static const int port_opened[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
                                      22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33};
    const int opened = port_opened[index % std::size(port_opened)];
#else
    const int opened = static_cast<int>(index % 34);
#endif
    half(rdram, 0x80098562, opened < 31 ? opened + 1 : screens[opened - 31]);
    half(rdram, 0x80098594, random.chance(50) ? 256 : 0);
    byte(rdram, 0x800a39d8, random.pick({0, 1, 3, 7, 15, 5, 14, 255}));
    half(rdram, 0x800a4170, random.next() & 0xffff);
    half(rdram, 0x800ce6a4, random.between(0, 4));
    half(rdram, 0x800ce6c0, random.between(0, 5));
    half(rdram, 0x800ce78c, random.between(3, 6));
    half(rdram, 0x800985d0, random.between(1, 4));
    half(rdram, 0x80089a90, random.between(0, 3));
    for (uint32_t port = 0; port < 4; ++port) half(rdram, 0x800a3a10 + port * 2, random.pick({0, 1, 1, 2, -1}));
    half(rdram, 0x800a3a58, random.chance(20));
    half(rdram, 0x800a3a56, random.chance(20));
    half(rdram, 0x800985f8, random.pick({-1, -1, 0, 3}));
    for (uint32_t i = 0; i < 8; ++i) half(rdram, 0x800ce7e6 + i * 2, random.between(0, 23));

    // Names of up to 12 letters, one for each player.
    for (uint32_t player = 0; player < 5; ++player) {
        const int letters = random.between(0, 12);
        for (int i = 0; i < 13; ++i)
            byte(rdram, 0x800a4819 + player * 13 + static_cast<uint32_t>(i), i < letters ? random.between('A', 'Z') : 0);
    }
    // The racers in a shuffled finishing order; now and then two share a place.
    const int count = random.chance(4) ? 0 : random.between(2, 16);
    half(rdram, 0x800ce7ac, count);
    std::array<int, 16> places;
    const int shuffled = opened == 25 ? count : 4;
    for (size_t i = 0; i < places.size(); ++i) places[i] = static_cast<int>(i) + 1;
    for (int i = shuffled; i > 1; --i)
        std::swap(places[static_cast<size_t>(i - 1)], places[random.below(static_cast<unsigned>(i))]);
    if (random.chance(15)) places[0] = places[2];
    for (uint32_t i = 0; i < 16; ++i) {
        half(rdram, racer(i + 1) + 6, places[i]);
        half(rdram, racer(i + 1) + 8, random.between(2, 7));
        half(rdram, 0x80901200 + (i + 1) * 2, random.between(0, 60));
    }
    for (uint32_t player = 0; player < 8; ++player) {
        half(rdram, kTimes + player * 8 + 2, random.chance(20) ? 60 : random.between(2, 4));
        half(rdram, kTimes + player * 8 + 4, random.between(0, 59));
        half(rdram, kTimes + player * 8 + 6, random.between(0, 59));
    }
    return {};
}

#ifndef LAMBO_GUEST_VANILLA
static bool port_arcade_panel(const std::vector<uint8_t>& initial) {
    std::vector<uint8_t> memory = initial;
    uint8_t* rdram = memory.data();
    half(rdram, 0x80098562, 11);
    run(func_8003CD84, memory, {}, kNoResult);
    return get_half(rdram, 0x8009859c) == 24 && get_half(rdram, 0x8009859e) == 40 &&
           get_half(rdram, 0x800985a0) == 296 && get_half(rdram, 0x800985a2) == 230;
}

// An automatic prompt is answered while setting up the menu screen, and the
// resulting screen is set up instead of the question.
static bool automatic_prompt_resolves(const std::vector<uint8_t>& initial) {
    std::vector<uint8_t> memory = initial;
    uint8_t* rdram = memory.data();
    Random random{0x51f15e5u};
    screen(rdram, random, 0);
    half(rdram, 0x80098560, 31);
    half(rdram, 0x80098562, 30);
    half(rdram, 0x800985f2, 5);
    automatic_prompt_answer = 1;
    run(func_8003CD84, memory, {}, kNoResult);
    automatic_prompt_answer = 0;
    const bool ok = get_half(rdram, 0x80098560) == 1 && get_half(rdram, 0x80098562) == 1 &&
                    get_half(rdram, 0x8009859c) == 52 && get_half(rdram, 0x8009859e) == 96 &&
                    get_half(rdram, 0x800985a0) == 268 && get_half(rdram, 0x800985a2) == 224;
    if (!ok)
        std::cerr << "automatic prompt did not set up the answer's screen\n";
    return ok;
}
#endif

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
#ifndef LAMBO_GUEST_VANILLA
    if (!port_arcade_panel(base)) {
        std::cerr << "Arcade series screen did not make room for the time bonus row\n";
        return 1;
    }
    if (!automatic_prompt_resolves(base)) return 1;
#endif
    return COMPARE_BODY(func_8003CD84, base, 6800, screen, {
        // An empty field, tested again inside a loop over the same field.
        0x8003cf25, 0x8003d02d});
}
