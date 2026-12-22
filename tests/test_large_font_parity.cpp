// USA large font parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8004C070);

constexpr uint32_t kText = 0x80500000u, kWidths = 0x8015da20u;

extern "C" {
// The original divides by the length, so it stops on an empty string.
void do_break(uint32_t) { std::abort(); }
unsigned int lambo_field_digit_texture(uint8_t* rdram, int digit, unsigned int original) {
    // The original makes no call here. The host's hook sat inside a half-written
    // command, which the host never reads, so only the arguments are compared.
    (void)rdram;
    calls.push_back({"digit texture", 0, {static_cast<uint32_t>(digit), original}});
    return digit >= 1 && digit <= 6 ? original : 0x80904000u + static_cast<uint32_t>(digit) * 0x900;
}
void lambo_get_digit_texture(uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = address(lambo_field_digit_texture(rdram, static_cast<int>(ctx->r4), low(ctx->r5)));
}
}

static std::vector<uint32_t> line(uint8_t* rdram, Random& random, unsigned) {
    static const char characters[] = "AABCDEFWWWYZ[\\]0123456789  /:.!az";
    word(rdram, 0x800a39cc, 0x80400000u);
    const uint32_t length = random.between(1, 14);
    for (uint32_t i = 0; i < length; ++i)
        byte(rdram, kText + i, random.chance(4) ? random.between(-128, -1) : characters[random.below(sizeof(characters) - 1)]);
    byte(rdram, kText + length, 0);
    for (uint32_t i = 0; i < 27; ++i) half(rdram, kWidths + i * 2, random.between(6, 24));
    const uint32_t noise = random.next() << 16;     // the callers' upper halves mean nothing
    return {kText, noise | static_cast<uint32_t>(random.between(0, 320)), noise | static_cast<uint32_t>(random.between(0, 240)),
            bits(random.pick({0, 1}) ? 1.0f : random.range(0.2f, 3.0f)), noise | static_cast<uint32_t>(random.between(0, 300))};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8004C070, base, 5000, line, {
        // An empty string, which stops the original at its division.
        0x8004b601, 0x8004b7a5, 0x8004b810, 0x8004b8d9, 0x8004bd11,
        // The compiler's division check for a length of -1.
        0x8004b820, 0x8004b828, 0x8004b829});
}
