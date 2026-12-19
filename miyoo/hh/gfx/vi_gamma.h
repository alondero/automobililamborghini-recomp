/* The N64 video interface's gamma correction (VI control bit 3): each 8-bit channel leaves as the square root of
 * its value. Automobili Lamborghini turns it on and authors its colours for it. */
#ifndef VI_GAMMA_H
#define VI_GAMMA_H
#include <stddef.h>
#include <stdint.h>

static inline void vi_gamma_build(uint8_t lut[256])
{
    for (uint32_t i = 0; i < 256; i++) {
        const uint32_t x = i * 255u;
        uint32_t r = 0;
        while ((r + 1) * (r + 1) <= x)
            r++;
        if (x - r * r > r)
            r++;
        lut[i] = (uint8_t) r;
    }
}

/* 0xAARRGGBB pixels; alpha is kept. */
static inline void vi_gamma_apply(uint32_t *dst, const uint32_t *src, size_t n, const uint8_t lut[256])
{
    for (size_t i = 0; i < n; i++) {
        const uint32_t p = src[i];
        dst[i] = (p & 0xFF000000u) | (uint32_t) lut[p >> 16 & 0xFF] << 16 | (uint32_t) lut[p >> 8 & 0xFF] << 8 | lut[p & 0xFF];
    }
}
#endif
