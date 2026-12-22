/* hh_mips64.h: libultra's 64-bit arithmetic helpers (__ull_div and its neighbours, ROM 0x8007DD80-0x8007E043), the only
 * code in the game that uses the upper halves of the MIPS registers. Decompiled from the ROM's instructions, so that
 * the recompiled code can hold registers in 32 bits (recomp/recomp.h). A shift count is taken modulo 64 and a multiply
 * keeps the low 64 bits, as dsllv, dsrlv, dsrav and dmultu do. Division by zero is a break in the ROM: the caller
 * checks for it. */
#ifndef HH_MIPS64_H
#define HH_MIPS64_H
#include <stdint.h>

static inline uint64_t hh_ull_rshift(uint64_t a, uint64_t n) { return a >> (n & 63u); }
static inline uint64_t hh_ll_lshift(uint64_t a, uint64_t n) { return a << (n & 63u); }
static inline uint64_t hh_ll_rshift(uint64_t a, uint64_t n) { return (uint64_t)((int64_t)a >> (n & 63u)); }
static inline uint64_t hh_ll_mul(uint64_t a, uint64_t b) { return a * b; }
static inline uint64_t hh_ull_div(uint64_t a, uint64_t b) { return a / b; }
static inline uint64_t hh_ull_rem(uint64_t a, uint64_t b) { return a % b; }

/* INT64_MIN / -1 is a break in the ROM: the caller checks for it too. */
static inline int hh_ll_overflows(uint64_t a, uint64_t b) { return a == 1ull << 63 && b == ~0ull; }
static inline uint64_t hh_ll_div(uint64_t a, uint64_t b) { return (uint64_t)((int64_t)a / (int64_t)b); }

/* the remainder with the divisor's sign (a floored division's) */
static inline uint64_t hh_ll_mod(uint64_t a, uint64_t b)
{
    int64_t r = (int64_t)a % (int64_t)b;
    if ((r < 0 && (int64_t)b > 0) || (r > 0 && (int64_t)b < 0))
        r += (int64_t)b;
    return (uint64_t)r;
}
#endif
