#include "display_list.h"

/* Recovered USA finish banner, func_80059C2C, runtime 0x8005902C..0x80059BAC
 * (ROM 0x59C2C..0x5A7AC). The 2D dispatcher calls it each frame for a player of
 * a two-player race who has finished. WINNER or FINISH grows, the place shrinks
 * into view, then the place stays with the total time and the best lap.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define banner_phase S16S(0x80098718u)          /* by player */
#define banner_clock S16S(0x80098728u)
enum { BANNER_TITLE, BANNER_PLACE, BANNER_TIMES };

#define hud_text ((s8 *)0x801797e0u)
#define LIST_SMALL_FONT 0x80166ff0u
#define word_winner U32_AT(0x8013e6d4u)
#define word_finish U32_AT(0x8013e6dcu)
#define word_ordinal ((const u32 *)0x8013e70cu) /* ST, ND, RD, TH */
#define word_place U32_AT(0x8013e71cu)
#define word_total_time U32_AT(0x8013e778u)
#define word_best_lap U32_AT(0x8013e7a4u)
#define race_time ((const RaceTime *)0x80098cb0u)       /* by player */
#define best_lap ((const RaceTime *)0x800987f8u)

#define TITLE_FRAMES 30
#define PLACE_CLOCK 20                          /* the clock advances by two */
#define TITLE_GROWTH F64_AT(0x8008e5f0u)        /* 0.066666 */
#define TITLE_FADE_FROM F64_AT(0x8008e5f8u)     /* 1.1 */
#define TITLE_FADE_ORIGIN F64_AT(0x8008e600u)   /* 1.1 */
#define TITLE_FADE_RATE F64_AT(0x8008e608u)     /* 140 */
#define TITLE_OPAQUE F64_AT(0x8008e610u)        /* 255 */
#define PLACE_SHRINK F64_AT(0x8008e618u)        /* 0.05 */
#define PLACE_OPAQUE F64_AT(0x8008e620u)        /* 255 */
#define OPAQUE 255

#define suffix scratch
#define suffix_x D_800986F8

void func_8004C070(u32 string, s32 x, s32 y, f32 scale, s32 opacity);   /* large font, centred */
void func_8004D468(u32 string, s32 x, s32 y, s32 flag);                 /* small font, centred */
void func_8005464C(s32 minutes, s32 seconds, s32 ticks);                /* a time into hud_text */

typedef struct {
    s16 player, side_by_side, x, y;
    f32 scale;
} Banner;

static void place_digit(const Banner *banner) {
    hud_text[0] = (s8)(racers[banner->player + 1].place + '0');
    hud_text[1] = 0;
}

/* ST is narrower, and sits further from the digit. */
static void find_suffix(const Banner *banner) {
    suffix = (s16)(racers[banner->player + 1].place - 1);
    if (suffix >= 4) suffix = 3;
    if (suffix != 0) suffix_x = (s16)(banner->x - (s16)(s32)(16.0f * banner->scale));
    else suffix_x = (s16)(banner->x - (s16)(s32)(26.0f * banner->scale));
}

static void title(const Banner *banner) {
    ++banner_clock[banner->player];
    if (banner_clock[banner->player] >= TITLE_FRAMES) {
        ++banner_phase[banner->player];
        banner_clock[banner->player] = 0;
    }
    work = (f32)((f64)(f32)banner_clock[banner->player] * TITLE_GROWTH + 0.5);
    if (TITLE_FADE_FROM < (f64)work)
        scratch = (s16)(s32)(TITLE_OPAQUE - ((f64)work - TITLE_FADE_ORIGIN) * TITLE_FADE_RATE);
    else
        scratch = OPAQUE;
    work = work * banner->scale;
    func_8004C070(racers[banner->player + 1].place == 1 ? word_winner : word_finish,
                  banner->x, banner->y, work, scratch);
}

/* The ordinal and PLACE slide in from the side, or from above and below. */
static void place(const Banner *banner) {
    const f32 scale = banner->scale;
    banner_clock[banner->player] = (s16)(banner_clock[banner->player] + 2);
    if (banner_clock[banner->player] >= PLACE_CLOCK) ++banner_phase[banner->player];
    work = (f32)(3.0 - (f64)(f32)banner_clock[banner->player] * PLACE_SHRINK);
    if (2.25 < (f64)work)
        scratch = (s16)(s32)(PLACE_OPAQUE - ((f64)work - 2.25) * 256.0);
    else
        scratch = OPAQUE;
    work = work * scale;
    place_digit(banner);
    func_8004C070((u32)hud_text, (s32)((f32)banner->x - 60.0f * scale), banner->y, work, scratch);
    find_suffix(banner);
    if (!banner->side_by_side) {
        func_8004C070(word_ordinal[suffix], suffix_x, (s32)((f32)banner->y - 10.0f * scale), scale, OPAQUE);
        func_8004C070(word_place,
                      (s32)((f32)((PLACE_CLOCK - banner_clock[banner->player]) * 8) +
                            ((f32)banner->x + 50.0f * scale)),
                      (s32)((f32)banner->y + 10.0f * scale), scale, OPAQUE);
    } else {
        /* The original reads player 1's clock here for both players. */
        func_8004C070(word_ordinal[suffix], suffix_x,
                      (s32)((f32)banner->y - 10.0f * scale -
                            (f32)((PLACE_CLOCK - banner_clock[0]) * 4)), scale, OPAQUE);
        func_8004C070(word_place, (s32)((f32)banner->x + 40.0f * scale),
                      (s32)((f32)((PLACE_CLOCK - banner_clock[banner->player]) * 8) +
                            ((f32)banner->y + 10.0f * scale)), scale, OPAQUE);
    }
}

static void write_time(const RaceTime *time) {
    func_8005464C(time->field[1], time->field[2], time->field[3]);
}

static void times(const Banner *banner) {
    const f32 scale = banner->scale;
    const s32 x = banner->x, y = banner->y;
    place_digit(banner);
    func_8004C070((u32)hud_text, (s32)((f32)x - 60.0f * scale), y, (f32)((f64)scale * 2.0), OPAQUE);
    find_suffix(banner);
    func_8004C070(word_ordinal[suffix], suffix_x, (s32)((f32)y - 10.0f * scale), scale, OPAQUE);
    func_8004C070(word_place, (s32)((f32)x + (banner->side_by_side ? 40.0f : 50.0f) * scale),
                  (s32)((f32)y + 10.0f * scale), scale, OPAQUE);

    draw_command(0x06000000u, LIST_SMALL_FONT);
    write_time(&race_time[banner->player]);
    if (!banner->side_by_side) {
        func_8004D468(word_total_time, x - 44, y + 70, 1);
        func_8004D468((u32)hud_text, x + 44, y + 70, 1);
        write_time(&best_lap[banner->player]);
        func_8004D468(word_best_lap, x - 44, y + 86, 1);
        func_8004D468((u32)hud_text, x + 36, y + 86, 1);
    } else {
        func_8004D468(word_total_time, x, y + 85, 1);
        func_8004D468((u32)hud_text, x, y + 97, 1);
        write_time(&best_lap[banner->player]);
        func_8004D468(word_best_lap, x, y + 117, 1);
        func_8004D468((u32)hud_text, x, y + 129, 1);
    }
}

__attribute__((section(".recomp_patch")))
void func_80059C2C(s32 player, s32 side_by_side, f32 scale, s32 x, s32 y) {
    const Banner banner = {(s16)player, (s16)side_by_side, (s16)x, (s16)y, scale};
    switch (banner_phase[banner.player]) {
    case BANNER_TITLE: title(&banner); break;
    case BANNER_PLACE: place(&banner); break;
    case BANNER_TIMES: times(&banner); break;
    }
}
