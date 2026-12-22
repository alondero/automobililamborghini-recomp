// USA menu scene setup parity against its generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_800389A4);

extern "C" {
void func_80038498(uint8_t* rdram, recomp_context*) { record("wait for display", rdram, {}); }
void func_80008E08(uint8_t* rdram, recomp_context* ctx) {
    record("load", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
void func_80011710(uint8_t* rdram, recomp_context*) { record("empty pools", rdram, {}); }
}

static std::vector<uint32_t> scene(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    for (uint32_t a = 0x80098500u; a < 0x80098600u; a += 4) word(rdram, a, random.next());
    for (uint32_t a = 0x800a3900u; a < 0x800a3a80u; a += 4) word(rdram, a, random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_800389A4, base, 64, scene, {});
}
