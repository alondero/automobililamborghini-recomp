#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../miyoo/hh/gfx/vi_gamma.h"
#include "../miyoo/hh/gfx/tile_fold.h"
#include "../miyoo/hh/gfx/alpha_cut.h"
#include "../miyoo/hh/gfx/tlut_slots.h"
#include "../miyoo/hh/gfx/tmem_oddswap.h"
#include "../miyoo/hh/gfx/tex_pad.h"

#define CLAMP(c, n) ((c) < 0 ? 0 : (c) >= (n) ? (n) - 1 : (c))

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static void gamma_curve(void) {
    uint8_t lut[256];
    vi_gamma_build(lut);
    CHECK(lut[0] == 0);
    CHECK(lut[255] == 255);
    CHECK(lut[64] == 128);
    /* the track's vertex colour 90 must reach the reference's mid grey */
    CHECK(lut[90] >= 150 && lut[90] <= 152);
    for (int i = 1; i < 256; i++) CHECK(lut[i] >= lut[i - 1]);
}

static void gamma_keeps_alpha_and_channel_order(void) {
    uint8_t lut[256];
    const uint32_t src[2] = { 0xFF400010u, 0x00FFFFFFu };
    uint32_t dst[2] = { 0, 0 };
    vi_gamma_build(lut);
    vi_gamma_apply(dst, src, 2, lut);
    CHECK(dst[0] == (0xFF000000u | (uint32_t) lut[0x40] << 16 | (uint32_t) lut[0x00] << 8 | lut[0x10]));
    CHECK(dst[1] == 0x00FFFFFFu);
}

/* A clamped tile wider than its mask period: the RDP clamps to the tile, then masks. */
static void fold_repeats_the_period_inside_each_row(void) {
    uint8_t buf[2 * 8];
    for (int i = 0; i < 16; i++) buf[i] = (uint8_t) (i + 1);
    tile_fold_s(buf, 8, 2, 8, 4);
    const uint8_t want[16] = { 1, 2, 3, 4, 1, 2, 3, 4, 9, 10, 11, 12, 9, 10, 11, 12 };
    CHECK(memcmp(buf, want, 16) == 0);
}

static void fold_leaves_row_padding_alone(void) {
    uint8_t buf[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    tile_fold_s(buf, 8, 1, 6, 2);
    const uint8_t want[8] = { 1, 2, 1, 2, 1, 2, 7, 8 };
    CHECK(memcmp(buf, want, 8) == 0);
}

static void fold_repeats_rows(void) {
    uint8_t buf[4 * 2] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    tile_fold_t(buf, 2, 4, 2);
    const uint8_t want[8] = { 1, 2, 3, 4, 1, 2, 3, 4 };
    CHECK(memcmp(buf, want, 8) == 0);
}

/* The menu frames load four 16-colour palettes side by side, then draw four tiles, one per palette. */
static void palettes_loaded_side_by_side_stay_apart(void) {
    static const uint8_t a[32], b[32], c[32], d[32];
    const uint8_t *slots[16] = { 0 };
    tlut_slots_load(slots, a, 0x100, 16);
    tlut_slots_load(slots, b, 0x110, 16);
    tlut_slots_load(slots, c, 0x120, 16);
    tlut_slots_load(slots, d, 0x130, 16);
    CHECK(slots[0] == a && slots[1] == b && slots[2] == c && slots[3] == d);
    CHECK(slots[4] == 0);
}

static void a_full_palette_fills_every_slot(void) {
    static const uint8_t big[512];
    const uint8_t *slots[16] = { 0 };
    tlut_slots_load(slots, big, 0x100, 256);
    for (int i = 0; i < 16; i++) CHECK(slots[i] == big + i * 32);
}

static void a_short_palette_replaces_the_one_before_it(void) {
    static const uint8_t full[32], brief[16], pair[48];
    const uint8_t *slots[16] = { 0 };
    tlut_slots_load(slots, full, 0x100, 16);
    tlut_slots_load(slots, full, 0x110, 16);
    tlut_slots_load(slots, brief, 0x100, 8);
    CHECK(slots[0] == brief && slots[1] == full);
    tlut_slots_load(slots, pair, 0x100, 24);
    CHECK(slots[0] == pair && slots[1] == pair + 32);
}

/* The arcade menu's circuit maps: half-strength lines, compared against a blend alpha of 0x20. */
static void the_game_sets_the_alpha_cut(void) {
    const int cut = alpha_cut_min(true, false, alpha_cut_threshold(true, false, 0x20));
    CHECK(cut == 0x20);
    CHECK(128 * 64 / 255 >= cut && 128 * 60 / 255 < cut);
    CHECK(alpha_cut_min(true, false, alpha_cut_threshold(true, false, 0)) == 0);
}

static void other_draws_keep_their_alpha_cut(void) {
    CHECK(alpha_cut_min(true, true, alpha_cut_threshold(false, false, 0x20)) == 0x55);
    CHECK(alpha_cut_min(false, false, alpha_cut_threshold(false, false, 0x20)) == 8);
}

static void the_stricter_of_threshold_and_coverage_decides(void) {
    CHECK(alpha_cut_min(true, true, alpha_cut_threshold(true, false, 0x20)) == 0x55);
    CHECK(alpha_cut_min(true, true, alpha_cut_threshold(true, false, 0x80)) == 0x80);
    CHECK(alpha_cut_coverage(ALPHA_CUT_NONE) == 32 && alpha_cut_coverage(0x10) == 32 && alpha_cut_coverage(0x80) == 0x80);
}

static void copy_mode_drops_clear_texels_at_any_threshold(void) {
    CHECK(alpha_cut_threshold(true, true, 0) == 1);
    CHECK(alpha_cut_threshold(true, true, 0x20) == 0x20);
}

static void a_clear_pixel_counts_only_for_depth(void) {
    CHECK(alpha_cut_drawn(0, true) == 0 && alpha_cut_drawn(0, false) == 1);
    CHECK(alpha_cut_drawn(0x20, true) == 0x20 && alpha_cut_drawn(0x20, false) == 0x20);
}

static void loads_outside_the_palette_area_are_ignored(void) {
    static const uint8_t a[32];
    const uint8_t *slots[16] = { 0 };
    tlut_slots_load(slots, a, 0x0F0, 16);
    tlut_slots_load(slots, a, 0x1F8, 16);
    for (int i = 0; i < 16; i++) CHECK(slots[i] == 0);
}

/* The track textures: one block load with no row step, so odd rows are read with their word halves swapped. */
static void odd_rows_swap_their_word_halves(void) {
    uint8_t src[3 * 8], dst[3 * 8];
    for (int i = 0; i < 24; i++) src[i] = (uint8_t) i;
    memset(dst, 0xEE, sizeof(dst));
    tmem_oddswap_rows(dst, src, 8, 3, 8);
    const uint8_t want[24] = { 0, 1, 2, 3, 4, 5, 6, 7, 12, 13, 14, 15, 8, 9, 10, 11, 16, 17, 18, 19, 20, 21, 22, 23 };
    CHECK(memcmp(dst, want, 24) == 0);
}

static void odd_row_swap_covers_whole_words_of_a_short_row(void) {
    uint8_t src[2 * 16], dst[2 * 16];
    for (int i = 0; i < 32; i++) src[i] = (uint8_t) i;
    memset(dst, 0xEE, sizeof(dst));
    tmem_oddswap_rows(dst, src, 16, 2, 5);
    CHECK(dst[0] == 0 && dst[4] == 4 && dst[8] == 0xEE);
    CHECK(dst[16] == 20 && dst[20] == 16 && dst[24] == 0xEE);
}

/* LAMBO_TEXPAD: every coordinate, in the image or past its edges, reads the same texel clamped to the padded size. */
static void a_padded_texture_clamps_to_the_same_texels(void) {
    static const int sizes[][2] = { { 31, 32 }, { 17, 17 }, { 32, 9 }, { 1, 3 }, { 64, 64 }, { 63, 33 } };
    static uint32_t src[64 * 64], dst[64 * 64 + 1];
    for (int i = 0; i < 64 * 64; i++) src[i] = 0x01000193u * (uint32_t) (i + 1);
    for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        const int w = sizes[k][0], h = sizes[k][1], pw = tex_pad_size(w), ph = tex_pad_size(h);
        CHECK(pw >= w && ph >= h && pw < 2 * w && ph < 2 * h && (pw & (pw - 1)) == 0 && (ph & (ph - 1)) == 0);
        dst[pw * ph] = 0xDEADBEEFu;
        tex_pad_fill(dst, pw, ph, src, w, h);
        CHECK(dst[pw * ph] == 0xDEADBEEFu);
        for (int y = -3; y < 70; y++)
            for (int x = -3; x < 70; x++)
                CHECK(dst[CLAMP(y, ph) * pw + CLAMP(x, pw)] == src[CLAMP(y, h) * w + CLAMP(x, w)]);
    }
}

int main(void) {
    a_padded_texture_clamps_to_the_same_texels();
    odd_rows_swap_their_word_halves();
    odd_row_swap_covers_whole_words_of_a_short_row();
    palettes_loaded_side_by_side_stay_apart();
    a_full_palette_fills_every_slot();
    a_short_palette_replaces_the_one_before_it();
    the_game_sets_the_alpha_cut();
    other_draws_keep_their_alpha_cut();
    the_stricter_of_threshold_and_coverage_decides();
    copy_mode_drops_clear_texels_at_any_threshold();
    a_clear_pixel_counts_only_for_depth();
    loads_outside_the_palette_area_are_ignored();
    gamma_curve();
    gamma_keeps_alpha_and_channel_order();
    fold_repeats_the_period_inside_each_row();
    fold_leaves_row_padding_alone();
    fold_repeats_rows();
    return failures != 0;
}
