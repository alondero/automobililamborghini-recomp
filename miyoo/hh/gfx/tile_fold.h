/* A clamped tile wider than its mask period: the RDP clamps the coordinate to the tile, then masks it, so the
 * period repeats inside the tile and the tile's last texel holds beyond it. These repeat the period through a
 * copy of the texels so that an importer can read the whole tile and clamp at its edge. */
#ifndef TILE_FOLD_H
#define TILE_FOLD_H
#include <stdint.h>
#include <string.h>

/* rows of `pitch` bytes; in each, bytes [period, row) repeat bytes [0, period) */
static inline void tile_fold_s(uint8_t *buf, uint32_t pitch, uint32_t rows, uint32_t row, uint32_t period)
{
    if (period == 0)
        return;
    for (uint32_t y = 0; y < rows; y++) {
        uint8_t *r = buf + (size_t) y * pitch;
        for (uint32_t i = period; i < row; i++)
            r[i] = r[i % period];
    }
}

/* rows [period, rows) repeat rows [0, period) */
static inline void tile_fold_t(uint8_t *buf, uint32_t pitch, uint32_t rows, uint32_t period)
{
    if (period == 0)
        return;
    for (uint32_t y = period; y < rows; y++)
        memcpy(buf + (size_t) y * pitch, buf + (size_t) (y % period) * pitch, pitch);
}
#endif
