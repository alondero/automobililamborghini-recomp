#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../miyoo/hh/gfx/vi_gamma.h"
#include "../miyoo/hh/gfx/tile_fold.h"
#include "../miyoo/hh/gfx/tlut_slots.h"
#include "../miyoo/hh/gfx/tmem_oddswap.h"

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

int main(void) {
    odd_rows_swap_their_word_halves();
    odd_row_swap_covers_whole_words_of_a_short_row();
    palettes_loaded_side_by_side_stay_apart();
    a_full_palette_fills_every_slot();
    loads_outside_the_palette_area_are_ignored();
    gamma_curve();
    gamma_keeps_alpha_and_channel_order();
    fold_repeats_the_period_inside_each_row();
    fold_leaves_row_padding_alone();
    fold_repeats_rows();
    return failures != 0;
}
