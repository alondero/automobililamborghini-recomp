// USA menu and HUD text parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8004CCB4);
PARITY_BODY(func_8004D468);
PARITY_BODY(func_8004D734);
PARITY_BODY(func_8004DB08);
extern "C" void do_break(uint32_t) { std::abort(); }

constexpr uint32_t kString = 0x80300000u;

static uint32_t loose(Random& random, int value) {
    return random.chance(60) ? static_cast<uint32_t>(value)
                             : (random.next() << 16) | (static_cast<uint32_t>(value) & 0xffffu);
}
static int coordinate(Random& random, int limit) {
    return random.chance(92) ? random.between(-30, limit) : static_cast<int>(random.next());
}
// Strings of the game's characters with many repeats, and now and then any byte.
static std::vector<uint32_t> text(uint8_t* rdram, Random& random, unsigned index, int shortest, int first) {
    static const char alphabet[] = "AABCDEEFGHIJKLMNOPQRSTUVWXYZ0123456789  .:'+-?!/[\\";
    word(rdram, 0x800a39ccu, 0x80400000u + 8 * random.below(64));
    half(rdram, 0x80098590u, random.between(-1, 256));
    for (uint32_t a : {0x800986d8u, 0x800986e8u, 0x80098730u, 0x8009870au}) half(rdram, a, static_cast<int>(random.next()));
    word(rdram, 0x80098840u, random.next());
    // Leftovers of the line before.
    for (uint32_t i = 0; i < 128; ++i) half(rdram, 0x8016f5d0u + i * 2, static_cast<int>(random.next()));
    const int length = index % 50 == 0 ? shortest : random.chance(90) ? random.between(1, 32) : random.between(33, 63);
    const bool any = random.chance(25);
    for (int i = 0; i < length; ++i)
        byte(rdram, kString + static_cast<uint32_t>(i),
             any && random.chance(50) ? random.between(first, 255) : alphabet[random.below(sizeof(alphabet) - 1)]);
    byte(rdram, kString + static_cast<uint32_t>(length), 0);
    return {kString, loose(random, coordinate(random, 340)), loose(random, coordinate(random, 260)),
            loose(random, random.pick({0, 1, 1, -1, 0x4000}))};
}
static std::vector<uint32_t> line(uint8_t* rdram, Random& random, unsigned index) { return text(rdram, random, index, 0, 1); }
// An empty string divides by zero, and the width table starts at the space.
static std::vector<uint32_t> plate(uint8_t* rdram, Random& random, unsigned index) { return text(rdram, random, index, 1, 32); }

static std::vector<uint32_t> number(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 16; ++i) byte(rdram, 0x801797e0u + i, static_cast<int>(random.next()));
    int digits = random.chance(85) ? random.between(1, 5) : random.pick({-3, 0, 6, 7, 8, 9, 12});
    int value = random.chance(70) ? random.between(0, 9999) : static_cast<int16_t>(random.next());
    if (random.chance(20)) value = random.pick({0, 9, 10, 99, 100, 999, 1000, 9999, 10000, 32767, -1, -32768});
    // The original never ends for a number that is not negative with eight digits.
    if (digits >= 8) value = -random.between(1, 32768);
    return {loose(random, value), loose(random, digits),
            random.chance(80) ? random.below(2) : random.next() & (random.chance(50) ? 0xffffff00u : 0xffffffffu)};
}

int main(int argc, char** argv) {
    const auto rom = read_rom(argc, argv);
    auto base = base_image(rom);
    // The font tables end past the part that base_image loads.
    load(base.data(), 0x80120000u, &rom[0x919f0], 0x40000);
    load(base.data(), 0x801e9eb0u, &rom[0x149610], 0xfb70);
    int failed = 0;
    failed |= COMPARE_BODY(func_8004CCB4, base, 4000, line, {});
    failed |= COMPARE_BODY(func_8004D468, base, 4000, line, {});
    failed |= COMPARE_BODY(func_8004D734, base, 4000, plate, {
        // An empty string, which stops the original at its division.
        0x8004cb75, 0x8004cc68, 0x8004cccd,
        // The compiler's division check for a length of -1.
        0x8004cc78, 0x8004cc80, 0x8004cc81});
    failed |= COMPARE_BODY(func_8004DB08, base, 4000, number, {});
    return failed;
}
