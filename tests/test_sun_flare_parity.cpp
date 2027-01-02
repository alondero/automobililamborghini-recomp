// USA lens flare parity against its generated ROM oracle.
#include "race_seam_stubs.h"
#include "retail_course.h"
using namespace parity;

PARITY_BODY(func_80036854);

constexpr uint32_t kPicture = 0x80600000u;

// Requests that only race setup makes.
extern "C" {
void lambo_field_grid_begin(uint8_t*) { std::abort(); }
void lambo_field_grid_end(uint8_t*) { std::abort(); }
int lambo_field_start_record(uint8_t*, int, int) { std::abort(); }

// Only the oracle calls these, at the former hook sites. The guest source writes
// the same RT64 commands itself, so the RAM comparison covers their words and place.
static void rect_aspect(uint8_t* rdram, uint32_t aspect) {
    for (const uint32_t value : {0x00525464u, 0x10000064u, 0x64000033u, aspect}) {
        const uint32_t cursor = static_cast<uint32_t>(MEM_W(0, address(0x800a39cc)));
        word(rdram, cursor, value);
        word(rdram, 0x800a39cc, cursor + 4);
    }
}
void lambo_flare_ws_aspect_stretch(uint8_t* rdram) { rect_aspect(rdram, 1); }
void lambo_flare_ws_aspect_reset(uint8_t* rdram) { rect_aspect(rdram, 0); }
}

static std::vector<uint32_t> view(uint8_t* rdram, Random& random, unsigned index) {
    pattern_tables(rdram);
    const int channel = random.between(1, 4);
    half(rdram, 0x800ce6aa, channel);
    const int bearing = random.between(0, 359);
    // The view is about 109 degrees wide; stay near it, and hide the sun now and then.
    half(rdram, 0x80900e00 + channel * 2, bearing);
    half(rdram, 0x800a2fb8, random.chance(4) ? 77 : bearing + random.between(-90, 90));
    floating(rdram, 0x800a2f90, random.range(-140.0f, 200.0f));
    word(rdram, 0x800a39cc, 0x80400000u);
    const int buffer = random.between(0, 1);
    half(rdram, 0x8008c184, buffer);
    word(rdram, 0x800c6c20 + buffer * 0x7a50, kPicture);
    // Three pictures: clear sky, a dark one, and one with a single dull colour in places.
    const unsigned kind = index % 8;
    for (uint32_t pixel = 0; pixel < 121 * 320 + 4; ++pixel) {
        uint32_t color = 0xf8f0e8ffu;
        if (kind == 0) color = 0x203040ffu;
        else if (kind == 1 && (pixel % 7) < 2) color ^= 0xffu << (8 * (1 + pixel % 3));
        word(rdram, kPicture + pixel * 4, color);
    }
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80036854, base, 1500, view, {
        // Conversions of an opacity (0 to 255) and a texture step (585 to 4096)
        // that are too large or negative.
        0x80036374, 0x800363bc, 0x800363f0, 0x800363f1, 0x80036419,
        0x800369bc, 0x800369f0, 0x800369f1, 0x80036a19,
        // A cut-off part with a negative step, or a positive one with the other sign.
        0x8003675c, 0x80036774, 0x80036775, 0x800367f9,
        0x80036878, 0x80036894, 0x80036895, 0x8003691d});
}
