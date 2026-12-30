// Services shared by the drawing bodies that use guest/display_list.h. The
// oracle reaches the probe through its old hooks, the guest through its calls.
#pragma once
#include "race_core_parity.h"

namespace parity {
// The matrix services only fill the 64 bytes at a0; any values will do.
inline void fill_matrix(uint8_t* rdram, uint32_t matrix) {
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t value = reply(0xffffffffu) * (2 * i + 1);
        word(rdram, matrix + i * 4, i < 8 ? value & 0x00ff00ffu : value);
    }
}
}

extern "C" {
void lambo_original_effects(uint8_t*, recomp_context* ctx) { ctx->r2 = 1; }
void lambo_rt_probe_emitter_begin(uint8_t* rdram, uint32_t entry) { parity::record("emitter begin", rdram, {entry}); }
void lambo_rt_probe_emitter_end(uint8_t* rdram, uint32_t entry) { parity::record("emitter end", rdram, {entry}); }
void lambo_emitter_begin(uint8_t* rdram, recomp_context* ctx) { lambo_rt_probe_emitter_begin(rdram, parity::low(ctx->r4)); }
void lambo_emitter_end(uint8_t* rdram, recomp_context* ctx) { lambo_rt_probe_emitter_end(rdram, parity::low(ctx->r4)); }
void func_80075278(uint8_t* rdram, recomp_context* ctx) {
    using namespace parity;
    record("translate", rdram, {low(ctx->r4), low(ctx->r5), low(ctx->r6), low(ctx->r7)});
    fill_matrix(rdram, low(ctx->r4));
}
}
