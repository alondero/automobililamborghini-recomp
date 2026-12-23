// USA pit entry parity against the generated ROM oracle.
#include "race_core_parity.h"
using namespace parity;

PARITY_BODY(func_8006AB20);
extern "C" void func_80070E48(uint8_t* rdram, recomp_context* ctx) {
    // What the original writes before and after this call.
    const uint32_t player = low(ctx->r4);
    record("reset pit display", rdram, {player, static_cast<uint32_t>(get_word(rdram, 0x8020fbccu)),
                                        static_cast<uint32_t>(get_word(rdram, 0x80229c88u))});
    word(rdram, 0x80229c84u, player + 5);
}

static std::vector<uint32_t> entry(uint8_t* rdram, Random& random, unsigned) {
    for (uint32_t i = 0; i < 40; i += 4) word(rdram, 0x80098848u + i, random.next());
    word(rdram, 0x8020fbccu, random.next());
    word(rdram, 0x80229c84u, random.next());
    word(rdram, 0x80229c88u, random.next());
    // Only the low half of the argument counts.
    const uint32_t player = random.below(4);
    return {random.chance(50) ? player : (random.next() << 16) | player};
}

int main(int argc, char** argv) {
    return COMPARE_BODY(func_8006AB20, base_image(read_rom(argc, argv)), 1000, entry, {});
}
