#include "car_bodies.h"

/* Recovered USA scalar helpers of the car contact step, runtime
 * 0x800642EC..0x80064B10: absolute value, sign, remainder and the arc
 * functions, which are power series. Angles are in radians.
 * Evidence: docs/contact-math-source.md. */

#define SMALLEST_SQUARE F64_AT(0x8008e850u)     /* 0.001 */
#define SMALLEST_Z F64_AT(0x8008e858u)          /* 0.001 */
#define TANGENT_LIMIT F64_AT(0x8008e860u)       /* 0.333819 */
#define SINE_LIMIT F64_AT(0x8008e868u)          /* 1.061174 */
#define HALF_TURN F32_AT(0x8008e870u)
#define QUARTER_TURN F32_AT(0x8008e874u)
#define QUARTER_BACK F32_AT(0x8008e878u)        /* minus a quarter turn */
#define SMALLEST_TANGENT F64_AT(0x8008e880u)    /* 0.001 */
#define QUARTER_TURN_EXACT F64_AT(0x8008e888u)

#define TANGENT_TERMS 5
#define SINE_TERMS 10

f32 arc_tangent_small(f32 tangent);
f32 arc_tangent_large(f32 tangent);
f32 arc_tangent_medium(f32 tangent);
f32 arc_cosine_of(f32 cosine_value);
f32 arc_sine_of(f32 sine_value);
f32 double_factorial(s32 number);
f32 copy_sign(f32 size, f32 sign);

static f32 sqrt_inline(f32 value) {
    f32 root;
    __asm__("sqrt.s %0, %1" : "=f"(root) : "f"(value));
    return root;
}

/* Remainder of a division, or 0 for a value up to 2. The only caller, for a car
 * at a wall, never runs. */
__attribute__((noinline, section(".recomp_patch")))
f32 division_remainder(f32 value, f32 step) {
    if (!(2.0 < (f64)value)) return 0.0f;
    return value - (f32)(s32)(value / step) * step;
}

__attribute__((noinline, section(".recomp_patch")))
f32 absolute_value(f32 value) {
    return (f64)value < 0.0 ? -value : value;
}

/* Angle of a direction from the z axis, -pi..pi. The size of the tangent picks
 * the series that is most exact there. */
__attribute__((noinline, section(".recomp_patch")))
f32 direction_angle(f32 x, f32 z) {
    if (!(SMALLEST_SQUARE < (f64)absolute_value(x * x + z * z))) return 0.0f;
    if (!(SMALLEST_Z < (f64)absolute_value(z))) return 0.0 < (f64)x ? QUARTER_TURN : QUARTER_BACK;

    const f32 tangent = x / z;
    f32 result;
    if ((f64)absolute_value(tangent) < TANGENT_LIMIT) {
        result = arc_tangent_small(tangent);
        if ((f64)tangent < 0.0) result = -result;
    } else if ((f64)absolute_value(tangent) < SINE_LIMIT) {
        result = arc_tangent_medium(tangent);
    } else {
        result = arc_tangent_large(tangent);
    }
    /* The result is the angle to the z axis without a sign up to here. */
    if ((f64)x < 0.0) result = -result;
    if (0.0 < (f64)z) return result;
    return copy_sign(HALF_TURN, result) - result;
}

/* Arc tangent of a small value: x - x^3/3 + x^5/5 - ... */
__attribute__((noinline, section(".recomp_patch")))
f32 arc_tangent_small(f32 tangent) {
    const f32 square = tangent * tangent;
    f32 sum = tangent, power = 1.0f, sign = -1.0f;
    if (!(SMALLEST_TANGENT < (f64)absolute_value(tangent))) return 0.0f;
    for (s32 i = 1; i < TANGENT_TERMS; ++i) {
        power *= square;
        sum += sign * tangent * power / (f32)(2 * i + 1);
        sign = -sign;
    }
    return sum;
}

/* Arc tangent of a large value through its cosine; never negative. */
__attribute__((noinline, section(".recomp_patch")))
f32 arc_tangent_large(f32 tangent) {
    return arc_cosine_of((f32)(1.0 / (f64)sqrt_inline((f32)((f64)(tangent * tangent) + 1.0))));
}

/* Arc tangent of a medium value through its sine; never negative. */
__attribute__((noinline, section(".recomp_patch")))
f32 arc_tangent_medium(f32 tangent) {
    return arc_sine_of(sqrt_inline((f32)(1.0 - 1.0 / ((f64)(tangent * tangent) + 1.0))));
}

/* Tangent. Nothing in the game calls it. */
__attribute__((noinline, section(".recomp_patch")))
f32 tangent_of(f32 turn) {
    const f32 sine_value = sine_of(turn);
    return sine_value / cosine_of(turn);
}

/* x + 1/2 x^3/3 + (1*3)/(2*4) x^5/5 + ... */
static f32 arc_sine(f32 value) {
    const f32 square = value * value;
    f32 sum = value, power = 1.0f;
    for (s32 i = 1; i < SINE_TERMS; ++i) {
        power *= square;
        const f32 below = double_factorial(2 * i) * (f32)(2 * i + 1);
        sum += value * power * double_factorial(2 * i - 1) / below;
    }
    return sum;
}

/* Arc cosine. */
__attribute__((noinline, section(".recomp_patch")))
f32 arc_cosine_of(f32 cosine_value) {
    return (f32)(QUARTER_TURN_EXACT - (f64)arc_sine(cosine_value));
}

/* Arc sine. */
__attribute__((noinline, section(".recomp_patch")))
f32 arc_sine_of(f32 sine_value) {
    return arc_sine(sine_value);
}

/* Double factorial: every second number down to 2 or 1. */
__attribute__((noinline, section(".recomp_patch")))
f32 double_factorial(s32 number) {
    f32 product = 1.0f;
    for (; number >= 2; number -= 2) product *= (f32)number;
    return product;
}

/* The size of the first value with the sign of the second. */
__attribute__((noinline, section(".recomp_patch")))
f32 copy_sign(f32 size, f32 sign) {
    const f32 value = absolute_value(size);
    return (f64)sign < 0.0 ? -value : value;
}
