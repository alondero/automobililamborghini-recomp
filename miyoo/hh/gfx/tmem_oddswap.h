/* A LoadBlock with no row step (dxt 0) leaves every row in TMEM as it is in memory, and the RDP samples odd rows
 * with the two 32-bit halves of each 64-bit word swapped. Games store such textures pre-swapped. */
#ifndef TMEM_ODDSWAP_H
#define TMEM_ODDSWAP_H
#include <stdint.h>
#include <string.h>

/* Copies `rows` rows of `pitch` bytes, `row` bytes of each rounded up to whole 64-bit words (never past `pitch`). */
static inline void tmem_oddswap_rows(uint8_t *dst, const uint8_t *src, uint32_t pitch, uint32_t rows, uint32_t row)
{
    uint32_t n = (row + 7u) & ~7u;
    if (n > pitch)
        n = pitch & ~7u;
    for (uint32_t y = 0; y < rows; y++) {
        const uint8_t *r = src + (size_t) y * pitch;
        uint8_t *d = dst + (size_t) y * pitch;
        if (y & 1)
            for (uint32_t i = 0; i < n; i++)
                d[i] = r[i ^ 4];
        else
            memcpy(d, r, n);
    }
}
#endif
