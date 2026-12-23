// USA menu panel, plate and arrow parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

#define BODIES(X) X(800486D8) X(80049024) X(80049894) X(8004A25C) X(8004A9B8) X(8004AC90) X(8004AFD8)
#define DECLARE(name) PARITY_BODY(func_##name);
BODIES(DECLARE)

extern "C" {
void func_8004C070(uint8_t* rdram, recomp_context* ctx) {
    record("title", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7), stacked(rdram, ctx, 0x10)});
}
void func_8004D734(uint8_t* rdram, recomp_context* ctx) {
    record("plate text", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    // The real one leaves its scratch behind and adds commands.
    half(rdram, 0x80098730u, static_cast<int>(reply(200)));
    word(rdram, 0x800a39ccu, static_cast<uint32_t>(get_word(rdram, 0x800a39ccu)) + 8 * (1 + reply(5)));
}
}

constexpr uint32_t kShown = 0x800985a4u, kTarget = 0x8009859cu;

static void menu(uint8_t* rdram, Random& random) {
    word(rdram, 0x800a39ccu, 0x80400000u + 8 * random.below(64));
    half(rdram, 0x80098830u, static_cast<int>(random.next()));
    const int screen = random.between(0, 33);
    half(rdram, 0x80098560u, screen);
    half(rdram, 0x80098562u, random.chance(75) ? screen : random.between(-1, 33));
    half(rdram, 0x8009858eu, random.between(0, 11));
    half(rdram, 0x80098590u, random.chance(50) ? random.pick({0, 1, 199, 200, 201, 255, -1, 256})
                                               : random.between(0, 255));
    half(rdram, 0x80098592u, random.chance(90) ? random.between(16, 255) : static_cast<int>(random.next()));
    half(rdram, 0x80098598u, random.pick({0, 0, 8, -8}));
    half(rdram, 0x800985aeu, random.between(0, 3));
    half(rdram, 0x800985b2u, random.between(-20, 340));
    half(rdram, 0x800985b4u, random.between(-20, 260));
    for (uint32_t port = 0; port < 4; ++port)
        half(rdram, 0x800a39e0u + port * 6,
             random.pick({0, 0x1000, 0x8000, 0x9000, 0x6fff, static_cast<int>(random.next())}));
    const int low_edges[] = {random.between(0, 150), random.between(0, 110)};
    const int edges[] = {low_edges[0], low_edges[1], random.between(152, 319), random.between(112, 239)};
    const bool still = random.chance(35), wild = random.chance(5);
    for (uint32_t i = 0; i < 4; ++i) {
        const int step = random.pick({0, 0, 1, -1, 7, -7, 8, -8, 9, -9, 40, -100});
        half(rdram, kTarget + i * 2, wild ? static_cast<int>(random.next()) : edges[i]);
        half(rdram, kShown + i * 2, wild && random.chance(50) ? static_cast<int>(random.next())
                                                              : edges[i] + (still ? 0 : step));
    }
}
// ROM callers do not extend a halfword argument, so its upper half can be anything.
static uint32_t loose(Random& random, int value) {
    return random.chance(60) ? static_cast<uint32_t>(value)
                             : (random.next() << 16) | (static_cast<uint32_t>(value) & 0xffffu);
}
static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    menu(rdram, random);
    return {};
}
static std::vector<uint32_t> area(uint8_t* rdram, Random& random, unsigned) {
    menu(rdram, random);
    int inset[4] = {random.between(0, 60), random.between(0, 60), random.between(-60, 0), random.between(-60, 0)};
    // Exactly 15, 16 or 17 pixels of room in one direction.
    const uint32_t axis = random.below(4);
    if (axis < 2)
        inset[axis + 2] = get_half(rdram, kShown + axis * 2) + inset[axis] + random.between(15, 17)
            - get_half(rdram, kShown + axis * 2 + 4);
    if (random.chance(3)) inset[random.below(4)] = static_cast<int>(random.next());
    std::vector<uint32_t> arguments;
    for (int value : inset) arguments.push_back(loose(random, value));
    return arguments;
}
static int coordinate(Random& random, int limit) {
    return random.chance(92) ? random.between(-30, limit) : static_cast<int>(random.next());
}
static int availability(uint8_t* rdram, Random& random) {
    if (random.chance(25)) return random.pick({-1, -1, -2, -32768});
    return random.chance(65) ? get_half(rdram, 0x8009858eu) : random.between(0, 11);
}
static std::vector<uint32_t> button(uint8_t* rdram, Random& random, unsigned) {
    menu(rdram, random);
    const int index = availability(rdram, random);
    if (index < 0 && random.chance(10)) half(rdram, 0x8009858eu, index);
    return {loose(random, random.between(0, 71)), loose(random, random.pick({96, 56, 97, 1, 0, 300, -7})),
            loose(random, coordinate(random, 340)), loose(random, coordinate(random, 260)), loose(random, index)};
}
static std::vector<uint32_t> value(uint8_t* rdram, Random& random, unsigned) {
    menu(rdram, random);
    std::vector<uint32_t> arguments;
    for (int i = 0; i < 3; ++i) arguments.push_back(loose(random, random.between(0, 71)));
    arguments.push_back(loose(random, coordinate(random, 340)));
    arguments.push_back(loose(random, coordinate(random, 260)));
    arguments.push_back(loose(random, random.pick({-1, 0, 1, 2, 3, -2, 0x100})));
    return arguments;
}
static std::vector<uint32_t> arrow(uint8_t* rdram, Random& random, unsigned) {
    menu(rdram, random);
    const int index = availability(rdram, random);
    if (index < 0 && random.chance(10)) half(rdram, 0x8009858eu, index);
    return {loose(random, random.chance(90) ? random.between(0, 3) : random.pick({-1, 4, 5})),
            loose(random, coordinate(random, 340)), loose(random, coordinate(random, 260)), loose(random, index)};
}

int main(int argc, char** argv) {
    const auto rom = read_rom(argc, argv);
    auto base = base_image(rom);
    load(base.data(), 0x801e9eb0u, &rom[0x149610], 0xfb70);
    int failed = 0;
    failed |= COMPARE_BODY(func_800486D8, base, 4000, frame, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80049024, base, 3000, area, {});
    failed |= COMPARE_BODY(func_80049894, base, 3000, area, {});
    failed |= COMPARE_BODY(func_8004A25C, base, 4000, button, {});
    failed |= COMPARE_BODY(func_8004A9B8, base, 1000, frame, {});
    failed |= COMPARE_BODY(func_8004AC90, base, 2000, value, {});
    failed |= COMPARE_BODY(func_8004AFD8, base, 4000, arrow, {});
    return failed;
}
