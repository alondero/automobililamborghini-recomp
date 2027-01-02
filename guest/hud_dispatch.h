#ifndef LAMBO_GUEST_HUD_DISPATCH_H
#define LAMBO_GUEST_HUD_DISPATCH_H

#include "display_commands.h"
#include "hud_anchor.h"
#include "race_text.h"
#include "race_world.h"

/* USA guest bindings for the per-frame 2D dispatcher at 0x8004FC60. What
 * other sources use too is in guest_globals.h. */

/* Text scratch buffer, as an address and by character. */
#define HUD_TEXT ((u32)text_buffer)
#define hud_text(index) text_buffer_signed[(s32)(index)]

/* The pause menu: which entries it shows, and their small words. */
enum {
    PAUSE_CONTINUE, PAUSE_RESTART, PAUSE_RETIRE, PAUSE_VIEW_ENTRY, PAUSE_SPLIT, PAUSE_UNUSED, PAUSE_LEAVE,
    PAUSE_ENTRIES,
    /* The port's two entries: one has the place that the original leaves empty, the other a
     * new one, which has no halfword in pause_entry_shown. */
    PAUSE_REPLAY = PAUSE_UNUSED, PAUSE_PHOTO = PAUSE_ENTRIES,
    PAUSE_PLACES
};
#define pause_entry_words S16S(0x80166f48u)
#define pause_entry_shown S16S(0x801797d0u)

/* Ordered game services called by the recovered body. Parameter names are
 * limited to what the call sites show. Floats that follow an integer first
 * argument travel as raw words under the o32 convention. */
void write_time_text(s32 a, s32 b, s32 c);
void draw_minimap(f32 x, f32 y, f32 turn_sine, f32 turn_cosine, f32 zoom, s32 shadow);
void draw_rev_counter(s32 player, s32 x, s32 y, f32 speed, f32 revs, f32 shift_revs, s32 gear);
void draw_place_readout(s32 rank, s32 x, s32 y);
void draw_chrome_lap_counter(s32 lap, s32 x, s32 y);
void draw_small_lap_counter(s32 lap, s32 x, s32 y);
void draw_speed_readout(s32 player, s32 x, s32 y);
void draw_gear_readout(s32 player, s32 x, s32 y);
void draw_curve_arrow(s32 a, s32 x, s32 y, f32 scale);
void draw_pit_lane_sign(s32 a, s32 x, s32 y, s32 d, f32 e);
void draw_finish_banner(s32 player, s32 b, f32 scale, s32 x, s32 y);
void draw_pit_gauges(s32 player);

#endif
