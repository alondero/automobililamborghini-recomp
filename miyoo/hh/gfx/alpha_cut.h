/* The lowest alpha a pixel may have and still be drawn. An alpha compare drops what is below the blend colour's alpha:
 * Automobili Lamborghini draws its menu circuit maps at half strength against 0x20. CVG_X_ALPHA edges, which the RDP
 * cuts by coverage, keep the renderer's own 0x55. */
#ifndef ALPHA_CUT_H
#define ALPHA_CUT_H
#include <stdbool.h>
#include <stdint.h>

/* 0: the draw sets no threshold of its own */
static inline int alpha_cut_threshold(bool compare, bool cvg_x_alpha, uint8_t blend_alpha)
{
    if (!compare || cvg_x_alpha)
        return 0;
    return blend_alpha ? blend_alpha : 1;
}

static inline int alpha_cut_min(bool texture_edge, int threshold)
{
    if (!texture_edge)
        return 8;
    return threshold ? threshold : 0x55;
}
#endif
