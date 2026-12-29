#ifndef LAMBO_GUEST_HUD_DISPATCH_H
#define LAMBO_GUEST_HUD_DISPATCH_H

#include "display_commands.h"
#include "hud_anchor.h"
#include "race_world.h"

/* USA guest bindings for the per-frame 2D dispatcher at 0x8004FC60. What
 * other sources use too is in guest_globals.h. Unknown storage keeps its
 * address as its name. */

/* Text scratch buffer and the two string-pointer tables drawn from it. */
#define HUD_TEXT 0x801797e0u
#define hud_text(index) S8_AT(HUD_TEXT + (u32)(s32)(index))
#define SMALL_STRINGS 0x8013e720u
#define LARGE_STRINGS 0x8013e6bcu
#define small_string(offset) U32_AT(SMALL_STRINGS + (offset))
#define large_string(offset) U32_AT(LARGE_STRINGS + (offset))
#define string_at(table, index) U32_AT((table) + (u32)((s32)(index) * 4))

#define D_80166F48(index) S16_AT(0x80166f48u + (u32)((s32)(index) * 2))
#define D_801797D0(index) S16_AT(0x801797d0u + (u32)((s32)(index) * 2))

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
