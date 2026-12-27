/* Where each of TMEM's sixteen 16-colour palettes was last loaded from. TLUT entries start at TMEM word 256, one
 * word each; a 4-bit tile's palette number p reads entries 16p..16p+15. Automobili Lamborghini loads several
 * 16-colour palettes side by side and then draws one tile per palette. */
#ifndef TLUT_SLOTS_H
#define TLUT_SLOTS_H
#include <stdint.h>

/* src: `count` 16-bit entries, loaded at TMEM word `tmem`. A slot follows the last load to cover its first entry:
 * a palette may be shorter than 16 colours. */
static inline void tlut_slots_load(const uint8_t *slots[16], const uint8_t *src, int tmem, int count)
{
    const int first = tmem - 256;
    for (int p = 0; p < 16; p++) {
        const int e = p * 16 - first;
        if (e >= 0 && e < count)
            slots[p] = src + e * 2;
    }
}
#endif
