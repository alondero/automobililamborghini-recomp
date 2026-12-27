/* The lowest alpha a pixel may have and still be drawn. An alpha compare drops what is below the blend colour's alpha:
 * Automobili Lamborghini draws its menu circuit maps at half strength against 0x20. CVG_X_ALPHA edges, which the RDP
 * cuts by coverage, use the renderer's own 0x55. A draw may ask for both: the stricter one decides. */
#ifndef ALPHA_CUT_H
#define ALPHA_CUT_H
#include <stdbool.h>
#include <stdint.h>

#define ALPHA_CUT_NONE (-1) /* the draw makes no compare; 0 is a compare that every pixel passes */

/* COPY mode compares the texel's one alpha bit, so a clear texel is dropped at any threshold. */
static inline int alpha_cut_threshold(bool compare, bool copy_mode, uint8_t blend_alpha)
{
    if (!compare)
        return ALPHA_CUT_NONE;
    return copy_mode && !blend_alpha ? 1 : blend_alpha;
}

static inline int alpha_cut_min(bool texture_edge, bool cvg_x_alpha, int threshold)
{
    if (!texture_edge)
        return 8;
    if (threshold == ALPHA_CUT_NONE)
        return 0x55;
    return cvg_x_alpha && threshold < 0x55 ? 0x55 : threshold;
}

/* A CVG_X_ALPHA draw without a texture's alpha covers no sample below 32 (one eighth). */
static inline int alpha_cut_coverage(int threshold)
{
    return threshold > 32 ? threshold : 32;
}

/* A pixel of alpha 0 leaves the picture as it was. It matters only to the depth buffer. */
static inline int alpha_cut_drawn(int cut, bool writes_depth)
{
    return cut > 0 || writes_depth ? cut : 1;
}
#endif
