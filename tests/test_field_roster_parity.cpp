// USA computer car draw parity against its generated ROM oracle.
#include "race_seam_stubs.h"
#include "retail_course.h"
using namespace parity;

PARITY_BODY(func_8000637C);

extern "C" {
void lambo_field_grid_begin(uint8_t*) {}
void lambo_field_grid_end(uint8_t*) {}
int lambo_field_start_record(uint8_t*, int, int authored) { return authored; }
void func_80075C30(uint8_t* rdram, recomp_context* ctx) {
    record("random", rdram, {});
    // Every value the draw can use, and bits outside its two fields.
    ctx->r2 = address(static_cast<uint32_t>(calls.size()) * 2654435761u >> 3);
}
}

static std::vector<uint32_t> field(uint8_t* rdram, Random& random, unsigned) {
    const int players = random.between(0, 4);
    half(rdram, 0x800ce6a4, players);
    half(rdram, 0x800ce7ac, random.pick({0, 2, 4, 6, 6, 6}));
    for (uint32_t i = 0; i < 8; ++i) {
        half(rdram, 0x800ce7d0u + i * 2, random.between(0, 9));
        half(rdram, 0x800ce7e8u + i * 2, random.between(0, 23));
    }
    for (uint32_t i = 0; i < 17; ++i) half(rdram, 0x80901000u + i * 2, random.between(-9, 99));
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8000637C, base, 4000, field, {});
}
