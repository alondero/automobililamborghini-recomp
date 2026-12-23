#include "race_world.h"

/* Recovered USA single-precision math, runtime 0x80074B20..0x8007505C and
 * 0x8007F020: square root, sine, cosine, a unit vector and the game's random
 * numbers. The race and menu bodies call them. Evidence:
 * docs/math-library-source.md. */

#define MATH __attribute__((noinline, section(".recomp_patch")))

#define NOT_A_NUMBER F32_AT(0x8008f100u)

/* The sign and exponent decide how an angle is handled. This index is the
 * exponent and the top mantissa bit, so two steps are one power of two. */
static s32 float_bits(f32 value) {
    const union { f32 value; s32 bits; } raw = { value };
    return raw.bits;
}
static s32 magnitude(f32 radians) { return float_bits(radians) >> 22 & 0x1ff; }
enum {
    BELOW_2_POW_MINUS_12 = 0x0e6,
    BELOW_1_5 = 0x0ff,
    BELOW_2_POW_28 = 0x136,
};

/* Sine and cosine have their own copy of the same constants. */
typedef struct {
    f64 unused;
    f64 terms[4];           /* of x^3, x^5, x^7 and x^9 */
    f64 turns_per_radian;   /* half turns: 1 / pi */
    f64 pi_high, pi_low;    /* pi in two parts, so the reduction stays exact */
    f32 too_large;          /* result for a huge angle: 0 */
} SineTable;
_Static_assert(__builtin_offsetof(SineTable, too_large) == 0x40, "result table");
#define sine_table (*(const SineTable *)0x8008ecb0u)
#define cosine_table (*(const SineTable *)0x8008ed00u)

/* The sine of an angle of at most a quarter turn. */
static f64 sine_series(f64 x, const SineTable *table) {
    const f64 square = x * x;
    const f64 *term = table->terms;
    const f64 sum = term[0] + (((term[3] * square + term[2]) * square) + term[1]) * square;
    return x * square * sum + x;
}

/* Removes `turns` half turns and restores the sign they cost. */
static f32 reduced_sine(f64 radians, f64 turns, s32 odd, const SineTable *table) {
    radians -= turns * table->pi_high;
    radians -= turns * table->pi_low;
    const f32 result = (f32)sine_series(radians, table);
    return odd ? -result : result;
}

/* The recompiler takes "x != x" for false, so the bits decide what is NaN. */
static f32 no_angle(f32 radians, const SineTable *table) {
    const s32 is_nan = (float_bits(radians) & 0x7fffffff) > 0x7f800000;
    return is_nan ? NOT_A_NUMBER : table->too_large;
}

MATH f32 func_80075720(f32 square) {
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(square));
    return root;
}

/* Sine of an angle in radians. */
MATH f32 func_80075730(f32 radians) {
    const s32 size = magnitude(radians);
    if (size < BELOW_1_5) {
        if (size < BELOW_2_POW_MINUS_12) return radians;
        return (f32)sine_series(radians, &sine_table);
    }
    if (size >= BELOW_2_POW_28) return no_angle(radians, &sine_table);
    const f64 wide = radians;
    const f64 half_turns = wide * sine_table.turns_per_radian;
    const s32 nearest = half_turns >= 0.0 ? (s32)(half_turns + 0.5) : (s32)(half_turns - 0.5);
    return reduced_sine(wide, (f64)nearest, nearest & 1, &sine_table);
}

/* Cosine of an angle in radians: the sine a quarter turn further on. */
MATH f32 func_800758F0(f32 radians) {
    if (magnitude(radians) >= BELOW_2_POW_28) return no_angle(radians, &cosine_table);
    const f64 wide = 0.0f < radians ? radians : -radians;
    const f64 half_turns = wide * cosine_table.turns_per_radian + 0.5;
    const s32 nearest = (s32)(half_turns + 0.5);
    return reduced_sine(wide, (f64)nearest - 0.5, nearest & 1, &cosine_table);
}

/* The next random number. The low 30 bits of a product are kept. */
#define random_seed U32_AT(0x8008d0e0u)
MATH u32 func_80075C30(void) {
    const u32 quadruple = random_seed * 4;
    return random_seed = (quadruple + 2) * (quadruple + 3) >> 2;
}

/* Scales a vector to length 1. A zero vector gives NaN. */
MATH void func_8007FC20(f32 *x, f32 *y, f32 *z) {
    const f32 inverse = 1.0f / func_80075720(*z * *z + (*x * *x + *y * *y));
    *x *= inverse;
    *y *= inverse;
    *z *= inverse;
}
