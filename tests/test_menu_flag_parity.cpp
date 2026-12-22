// USA menu background parity against its generated ROM oracle.
#include "emitter_stubs.h"
using namespace parity;

PARITY_BODY(func_8004384C);

static void matrix_service(const char* name, uint8_t* rdram, recomp_context* ctx, int stack_words) {
    std::vector<uint32_t> arguments = {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)};
    for (int i = 0; i < stack_words; ++i) arguments.push_back(stacked(rdram, ctx, 0x10 + i * 4));
    record(name, rdram, std::move(arguments));
}

extern "C" {
void do_break(uint32_t) { std::abort(); }
void func_80076024(uint8_t* rdram, recomp_context* ctx) {
    matrix_service("rotate", rdram, ctx, 1);
    fill_matrix(rdram, low(ctx->r4));
}
void func_80075500(uint8_t* rdram, recomp_context* ctx) {
    matrix_service("perspective", rdram, ctx, 3);
    fill_matrix(rdram, low(ctx->r4));
    half(rdram, low(ctx->r5), static_cast<int>(reply(65536)));
}
void func_80076338(uint8_t* rdram, recomp_context* ctx) {
    matrix_service("look at", rdram, ctx, 6);
    fill_matrix(rdram, low(ctx->r4));
}
void func_800767F0(uint8_t* rdram, recomp_context* ctx) {
    matrix_service("look at with shine", rdram, ctx, 7);
    fill_matrix(rdram, low(ctx->r4));
    word(rdram, low(ctx->r5), reply(0xffffffffu));
}
void func_80045BDC(uint8_t* rdram, recomp_context* ctx) { matrix_service("flag", rdram, ctx, 7); }
}

static std::vector<uint32_t> frame(uint8_t* rdram, Random& random, unsigned) {
    pattern_tables(rdram);
    half(rdram, 0x8008c184, random.between(0, 1));
    half(rdram, 0x800a2dbe, random.between(0, 2));
    word(rdram, 0x800a39c8, 0x80100000u + random.below(16) * 0x1000);
    for (uint32_t task = 0; task < 2; ++task) word(rdram, 0x800c6c20 + task * 0x7a50, 0x80380000u + task * 0x26000);
    const int near = random.between(0, 995);
    half(rdram, 0x800a39c0, near);
    half(rdram, 0x800a39c2, near + random.between(2, 800));
    for (uint32_t i = 0; i < 3; ++i) {
        byte(rdram, 0x800a39c4 + i, static_cast<int>(random.next() & 0xff));
        floating(rdram, 0x80900604 + i * 0x100, random.range(-8.0f, 8.0f));
    }
    floating(rdram, 0x800a2f8c, random.chance(20) ? random.range(255.0f, 256.0f) : random.range(0.0f, 255.0f));
    return {};
}

int main(int argc, char** argv) {
    const auto base = base_image(read_rom(argc, argv));
    return COMPARE_BODY(func_8004384C, base, 2000, frame, {
        // The compiler's checks of the two fog divisions: a range of 0 or -1.
        0x80042fb8, 0x80042fc8, 0x80042fd0, 0x80042fd1, 0x8004300c, 0x8004301c, 0x80043024, 0x80043025});
}
