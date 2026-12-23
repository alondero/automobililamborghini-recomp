#ifndef LAMBO_GUEST_HUD_DISPATCH_H
#define LAMBO_GUEST_HUD_DISPATCH_H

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

#define D_800986D0(index) S16_AT(0x800986d0u + (u32)((s32)(index) * 2))
#define D_800986E0(index) S16_AT(0x800986e0u + (u32)((s32)(index) * 2))
#define D_800986F0 S16_AT(0x800986f0u)
#define D_80098700 S16_AT(0x80098700u)
#define D_800CE7C4 S16_AT(0x800ce7c4u)
#define D_80166F48(index) S16_AT(0x80166f48u + (u32)((s32)(index) * 2))
#define D_801797D0(index) S16_AT(0x801797d0u + (u32)((s32)(index) * 2))

/* Ordered game services called by the recovered body. Parameter names are
 * limited to what the call sites show. Floats that follow an integer first
 * argument travel as raw words under the o32 convention. */
void func_8005464C(s32 a, s32 b, s32 c);
void func_80054FFC(f32 x, f32 y, f32 turn_sine, f32 turn_cosine, f32 zoom, s32 shadow);
void func_80056318(s32 player, s32 x, s32 y, f32 speed, f32 revs, f32 shift_revs, s32 gear);
void func_800583B8(s32 rank, s32 x, s32 y);
void func_80058464(s32 lap, s32 x, s32 y);
void func_80058530(s32 lap, s32 x, s32 y);
void func_80058614(s32 player, s32 x, s32 y);
void func_80058770(s32 player, s32 x, s32 y);
void func_80058C48(s32 a, s32 x, s32 y, f32 scale);
void func_80059564(s32 a, s32 x, s32 y, s32 d, f32 e);
void func_80059C2C(s32 player, s32 b, f32 scale, s32 x, s32 y);
void func_800717E0(s32 player);

/* Host seams. lambo_hud_anchor passes one enum hud_anchor request; the host
 * may append extended display-list commands through the shared cursor.
 * lambo_hud_blue_bar_removed returns nonzero when the decorative strip is
 * disabled. Neither receives a guest pointer. */
void lambo_hud_anchor(s32 request);
s32 lambo_hud_blue_bar_removed(void);

#endif
