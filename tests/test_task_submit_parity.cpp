// USA graphics task submit parity against its generated ROM oracle.
#include "menu_seam_stubs.h"
using namespace parity;

PARITY_BODY(func_80006018);

extern "C" {
void func_80075A60(uint8_t* rdram, recomp_context* ctx) { record("write back", rdram, {low(ctx->r4), low(ctx->r5)}); }
void osSendMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    record("send", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
}
}

static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    const int index = random.between(0, 1);
    const uint32_t slot = 0x800bf1d8u + static_cast<uint32_t>(index) * 0x7a50u;
    half(rdram, 0x8008c184, index);
    word(rdram, 0x800a39cc, slot + 0x228u + random.below(0x7800 / 4) * 4);
    word(rdram, 0x80098848, random.next());
    half(rdram, 0x80098270, random.pick({0, 1, 32767, -1}));
    for (uint32_t i = 0; i < 2; ++i) word(rdram, 0x800c6c20u + i * 0x7a50u, random.next());
    for (uint32_t i = 0; i < 0x68; i += 4) word(rdram, slot + i, random.next());
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_80006018, base, 1000, frame, {});
}
