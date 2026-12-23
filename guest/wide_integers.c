#include "race_world.h"

/* Recovered USA 64-bit integer helpers, runtime 0x8007D180..0x8007D440. The
 * compiler of the game called them for every operation on a 64-bit number; the
 * timer and counter code uses them. The original has 64-bit instructions. Here
 * a number is a pair of registers, so division is written out. Evidence:
 * docs/math-library-source.md. */

typedef signed long long s64;
typedef unsigned long long u64;

#define WIDE __attribute__((noinline, section(".recomp_patch")))

typedef struct { u64 quotient, remainder; } Division;

/* Long division, one bit at a time. A zero divisor traps in the original. */
static Division divide(u64 number, u64 divisor) {
    Division result = { number, 0 };
    s32 bits = 64;
    if (!(number >> 32)) {      /* the usual case: start at the low word */
        result.quotient = number << 32;
        bits = 32;
    }
    while (bits-- > 0) {
        const u32 lost = (u32)(result.remainder >> 63);
        result.remainder = result.remainder << 1 | result.quotient >> 63;
        result.quotient <<= 1;
        if (lost || result.remainder >= divisor) {
            result.remainder -= divisor;
            result.quotient |= 1;
        }
    }
    return result;
}

static u64 distance(s64 number) { return number < 0 ? -(u64)number : (u64)number; }

/* Only the low six bits of a shift count matter. */
WIDE u64 func_8007DD80(u64 number, u64 count) { return number >> (count & 63); }
WIDE u64 func_8007DE24(u64 number, u64 count) { return number << (count & 63); }
WIDE s64 func_8007E014(s64 number, u64 count) { return number >> (count & 63); }

WIDE u64 func_8007DEE8(u64 a, u64 b) { return a * b; }

WIDE u64 func_8007DDAC(u64 number, u64 divisor) { return divide(number, divisor).remainder; }
WIDE u64 func_8007DE50(u64 number, u64 divisor) { return divide(number, divisor).remainder; }
WIDE u64 func_8007DDE8(u64 number, u64 divisor) { return divide(number, divisor).quotient; }

/* Rounds toward zero. */
WIDE s64 func_8007DE8C(s64 number, s64 divisor) {
    const u64 quotient = divide(distance(number), distance(divisor)).quotient;
    return (s64)((number ^ divisor) < 0 ? -quotient : quotient);
}

/* The remainder takes the sign of the divisor. */
WIDE s64 func_8007DF78(s64 number, s64 divisor) {
    const u64 size = divide(distance(number), distance(divisor)).remainder;
    s64 remainder = (s64)(number < 0 ? -size : size);
    if ((remainder < 0 && divisor > 0) || (remainder > 0 && divisor < 0)) remainder += divisor;
    return remainder;
}

/* A negative divisor becomes a huge unsigned one. */
WIDE void func_8007DF18(u64 *quotient, u64 *remainder, u64 number, s32 divisor) {
    const Division result = divide(number, (u64)(s64)(s16)divisor);
    *quotient = result.quotient;
    *remainder = result.remainder;
}
