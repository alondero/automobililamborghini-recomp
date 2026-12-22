/* A clamped texture padded to a power of two (LAMBO_TEXPAD, gfx_soft.c tex_pad): the fast span loops read a texel at
 * c & (size - 1). The copy repeats the last column (row) up to the next power of two, so a coordinate clamped to the
 * padded size reads the texel it reads when clamped to the real one. */
#ifndef TEX_PAD_H
#define TEX_PAD_H
#include <stdint.h>
#include <string.h>

/* the smallest power of two >= n (n >= 1) */
static inline int tex_pad_size(int n)
{
    int p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

/* src (w x h) into dst (pw x ph, pw >= w, ph >= h) */
static inline void tex_pad_fill(uint32_t *dst, int pw, int ph, const uint32_t *src, int w, int h)
{
    for (int y = 0; y < ph; y++) {
        const uint32_t *row = src + (y < h ? y : h - 1) * w;
        memcpy(dst + y * pw, row, (size_t)w * sizeof(*dst));
        for (int x = w; x < pw; x++)
            dst[y * pw + x] = row[w - 1];
    }
}
#endif
