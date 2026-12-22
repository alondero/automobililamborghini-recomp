/* Reads "<a> <b>" hex lines; prints every helper's result (tests/test_miyoo_mips64.py has the expected values). */
#include <inttypes.h>
#include <stdio.h>
#include "hh_mips64.h"

int main(void)
{
    uint64_t a, b;
    while (scanf("%" SCNx64 " %" SCNx64, &a, &b) == 2) {
        const int zero = b == 0, bad = zero || hh_ll_overflows(a, b);
        printf("%" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 "\n",
               hh_ull_rshift(a, b), hh_ll_lshift(a, b), hh_ll_rshift(a, b), hh_ll_mul(a, b),
               zero ? 0 : hh_ull_div(a, b), zero ? 0 : hh_ull_rem(a, b), bad ? 0 : hh_ll_div(a, b), bad ? 0 : hh_ll_mod(a, b));
    }
    return 0;
}
