// USA controller polling parity against the generated ROM oracles.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_80074D30);
PARITY_BODY(func_80074DF4);
PARITY_BODY(func_80074E9C);

constexpr uint32_t kBlock = 0x8011c640u, kPads = 0x80300000u;

// The transfer sees the whole block, so each service logs it.
static void with_block(const char* name, uint8_t* rdram, std::vector<uint32_t> values) {
    for (uint32_t i = 0; i < 17; ++i) values.push_back(static_cast<uint32_t>(get_word(rdram, kBlock + i * 4)));
    record(name, rdram, values);
}
extern "C" {
void func_8007F710(uint8_t* rdram, recomp_context*) { with_block("take", rdram, {}); }
void func_8007F754(uint8_t* rdram, recomp_context*) { with_block("give back", rdram, {}); }
void func_8007F780(uint8_t* rdram, recomp_context* ctx) {
    with_block("transfer", rdram, {low(ctx->r4), low(ctx->r5)});
    ctx->r2 = static_cast<gpr>(static_cast<int>(reply(3)) - 1);
}
void osRecvMesg_recomp(uint8_t* rdram, recomp_context* ctx) {
    with_block("wait", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6)});
    ctx->r2 = 0;
}
}

static std::vector<uint32_t> pads(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 0x50; i += 4) word(rdram, kBlock + i, random.next());
    for (uint32_t i = 0; i < 0x40; i += 4) word(rdram, kPads + i, random.next());
    for (uint32_t port = 0; port < 4; ++port)  // most replies carry no failure bits
        if (random.chance(70)) byte(rdram, kBlock + port * 8 + 2, random.between(0, 63));
    byte(rdram, kBlock + 0x40, random.pick({0, 1, 1, 2, 255}));
    byte(rdram, kBlock + 0x41, random.between(0, 4));
    return {kPads};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    int failed = 0;
    failed |= COMPARE_BODY(func_80074D30, base, 2000, pads, {}, 1, kInteger);
    failed |= COMPARE_BODY(func_80074DF4, base, 3000, pads, {});
    failed |= COMPARE_BODY(func_80074E9C, base, 1000, pads, {});
    return failed;
}
