/* hh_mips64.c: the game's calls to libultra's 64-bit helpers (hh_mips64.h). A 64-bit argument comes in two registers,
 * upper half first; the ROM stores the argument registers into the caller's home slots (sp + 0 to 12) before it uses
 * them, and so does this. */
#include <stdint.h>
#include "recomp.h"
#include "lambo_hle.h"
#include "hh_xram.h"
#include "hh_mips64.h"

static uint64_t pair(uint32_t hi, uint32_t lo) { return (uint64_t)hi << 32 | lo; }

static void ret(recomp_context *ctx, uint64_t v)
{
    ctx->r2 = (uint32_t)(v >> 32);
    ctx->r3 = (uint32_t)v;
}

static void home_args(recomp_context *ctx)
{
    hh_wr32(ctx->r29, ctx->r4);
    hh_wr32(ctx->r29 + 4, ctx->r5);
    hh_wr32(ctx->r29 + 8, ctx->r6);
    hh_wr32(ctx->r29 + 12, ctx->r7);
}

#define A pair(ctx->r4, ctx->r5)
#define B pair(ctx->r6, ctx->r7)
#define HELPER(name) void name(uint8_t *rdram, recomp_context *ctx)

HELPER(func_8007DD80) { home_args(ctx); ret(ctx, hh_ull_rshift(A, B)); }
HELPER(func_8007DDAC) { home_args(ctx); if (B == 0) do_break(0x8007D1D0u); ret(ctx, hh_ull_rem(A, B)); }
HELPER(func_8007DDE8) { home_args(ctx); if (B == 0) do_break(0x8007D20Cu); ret(ctx, hh_ull_div(A, B)); }
HELPER(func_8007DE24) { home_args(ctx); ret(ctx, hh_ll_lshift(A, B)); }
HELPER(func_8007DE50) { home_args(ctx); if (B == 0) do_break(0x8007D274u); ret(ctx, hh_ull_rem(A, B)); }
HELPER(func_8007DE8C)
{
    home_args(ctx);
    if (B == 0) do_break(0x8007D2B4u);
    if (hh_ll_overflows(A, B)) do_break(0x8007D2D0u);
    ret(ctx, hh_ll_div(A, B));
}
HELPER(func_8007DEE8) { home_args(ctx); ret(ctx, hh_ll_mul(A, B)); }

/* __ull_divremi(u64 *quot, u64 *rem, u64 n, u16 d): d is read as a signed halfword from the stack */
HELPER(func_8007DF18)
{
    const uint64_t n = B, d = (uint64_t)(int64_t)(int16_t)hh_rd16(ctx->r29 + 0x12);
    uint64_t v;
    hh_wr32(ctx->r29 + 8, ctx->r6);
    hh_wr32(ctx->r29 + 12, ctx->r7);
    if (d == 0) do_break(0x8007D33Cu);
    v = hh_ull_div(n, d);
    hh_wr32(ctx->r4, (uint32_t)(v >> 32));
    hh_wr32(ctx->r4 + 4, (uint32_t)v);
    v = hh_ull_rem(n, d);
    hh_wr32(ctx->r5, (uint32_t)(v >> 32));
    hh_wr32(ctx->r5 + 4, (uint32_t)v);
}

HELPER(func_8007DF78)
{
    uint64_t r;
    home_args(ctx);
    if (B == 0) do_break(0x8007D3A4u);
    if (hh_ll_overflows(A, B)) do_break(0x8007D3C0u);
    r = hh_ll_mod(A, B);
    hh_wr32(ctx->r29 - 8, (uint32_t)(r >> 32)); /* its one local */
    hh_wr32(ctx->r29 - 4, (uint32_t)r);
    ret(ctx, r);
}
HELPER(func_8007E014) { home_args(ctx); ret(ctx, hh_ll_rshift(A, B)); }
