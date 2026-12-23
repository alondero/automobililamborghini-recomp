#ifndef LAMBO_GUEST_HUD_DISPATCH_H
#define LAMBO_GUEST_HUD_DISPATCH_H

#include "hud_anchor.h"

/* USA guest bindings for the per-frame 2D dispatcher at 0x8004FC60. All
 * accesses compile for the big-endian MIPS guest and are never cast over host
 * RDRAM. Unknown storage keeps its address as its name. Racer, vehicle and
 * racer-to-body tables use the port's expanded race-field storage. */
typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed int s32;
typedef unsigned int u32;
typedef float f32;
typedef double f64;

#define S8_AT(address) (*(s8 *)(u32)(address))
#define U8_AT(address) (*(u8 *)(u32)(address))
#define S16_AT(address) (*(s16 *)(u32)(address))
#define U16_AT(address) (*(u16 *)(u32)(address))
#define S32_AT(address) (*(s32 *)(u32)(address))
#define U32_AT(address) (*(u32 *)(u32)(address))
#define F32_AT(address) (*(f32 *)(u32)(address))
#define F64_AT(address) (*(f64 *)(u32)(address))

/* Shared display-list write cursor: every emitter stores one 8-byte command
 * and advances it by 8. */
#define display_list_cursor U32_AT(0x800a39ccu)

#define player_count S16_AT(0x800ce6a4u)
#define current_channel S16_AT(0x800ce6aau)
#define race_mode S16_AT(0x800ce6b4u)
#define game_tick S32_AT(0x800a2d00u)

/* Relocated race tables: racers 0x800A5EE8 -> 0x80902000 (stride 0x84),
 * vehicles 0x800B69A8 -> 0x80910000 (stride 0x10C), racer-to-body map
 * 0x800CE818 -> 0x80901100 (s16 entries). */
#define RACER(index) (0x80902000u + (u32)(s32)(index) * 0x84u)
#define VEHICLE(index) (0x80910000u + (u32)(s32)(index) * 0x10cu)
#define BODY_OF(index) S16_AT(0x80901100u + (u32)(s32)(index) * 2u)

/* Racer record fields with evidence from their consumers: +0x04 is passed
 * to the RANK drawer and +0x08 to the LAP drawers. Other offsets stay raw. */
#define RACER_RANK 0x04
#define RACER_LAP 0x08
#define racer_s16(index, offset) S16_AT(RACER(index) + (offset))
#define racer_f32(index, offset) F32_AT(RACER(index) + (offset))

/* Vehicle +0x90 is the s32 speed documented in docs/race-ai-source.md. */
#define VEHICLE_SPEED 0x90

/* Text scratch buffer and the two string-pointer tables drawn from it. */
#define HUD_TEXT 0x801797e0u
#define hud_text(index) S8_AT(HUD_TEXT + (u32)(s32)(index))
#define SMALL_STRINGS 0x8013e720u
#define LARGE_STRINGS 0x8013e6bcu
#define small_string(offset) U32_AT(SMALL_STRINGS + (offset))
#define large_string(offset) U32_AT(LARGE_STRINGS + (offset))
#define string_at(table, index) U32_AT((table) + (u32)((s32)(index) * 4))

/* Per-controller button halfwords. The body clears bits in the first and
 * sets the same bits in the second. */
#define pressed_buttons(index) U16_AT(0x800a3a00u + (u32)((s32)(index) * 2))
#define consumed_buttons(index) U16_AT(0x800a39f8u + (u32)((s32)(index) * 2))

#define D_8008C188 S16_AT(0x8008c188u)
#define D_8009869C S16_AT(0x8009869cu)
#define D_800986A0 S16_AT(0x800986a0u)
#define D_800986B0(index) S16_AT(0x800986b0u + (u32)((s32)(index) * 2))
#define D_800986C0(index) S16_AT(0x800986c0u + (u32)((s32)(index) * 2))
#define D_800986C8 S16_AT(0x800986c8u)
#define D_800986D0(index) S16_AT(0x800986d0u + (u32)((s32)(index) * 2))
#define D_800986D8 S16_AT(0x800986d8u)
#define D_800986E0(index) S16_AT(0x800986e0u + (u32)((s32)(index) * 2))
#define D_800986E8 S16_AT(0x800986e8u)
#define D_800986F0 S16_AT(0x800986f0u)
#define D_800986F8 S16_AT(0x800986f8u)
#define D_80098700 S16_AT(0x80098700u)
#define D_80098718 S16_AT(0x80098718u)
#define D_80098728 S16_AT(0x80098728u)
#define D_80098730 S16_AT(0x80098730u)
#define D_800987E8(index) S16_AT(0x800987e8u + (u32)((s32)(index) * 2))
#define D_80098830 S16_AT(0x80098830u)
#define D_800A2D08 S16_AT(0x800a2d08u)
#define D_800A39DA S16_AT(0x800a39dau)
#define D_800A3A10 U16_AT(0x800a3a10u)
#define D_800CE6B0 S16_AT(0x800ce6b0u)
#define D_800CE76E S16_AT(0x800ce76eu)
#define D_800CE790 F32_AT(0x800ce790u)
#define D_800CE7B0 S16_AT(0x800ce7b0u)
#define D_800CE7BC S16_AT(0x800ce7bcu)
#define D_800CE7C4 S16_AT(0x800ce7c4u)
#define D_800CE802 S16_AT(0x800ce802u)
#define D_800CE808 S16_AT(0x800ce808u)
#define D_800CE810 S16_AT(0x800ce810u)
#define D_80166F48(index) S16_AT(0x80166f48u + (u32)((s32)(index) * 2))
#define D_801797D0(index) S16_AT(0x801797d0u + (u32)((s32)(index) * 2))

/* Ordered game services called by the recovered body. Parameter names are
 * limited to what the call sites show. Floats that follow an integer first
 * argument travel as raw words under the o32 convention. */
void func_8004C070(u32 string, s32 x, s32 y, f32 scale, s32 alpha);
void func_8004CCB4(u32 string, s32 x, s32 y, s32 flag);
void func_8004D468(u32 string, s32 x, s32 y, s32 flag);
void func_8004DB08(s32 value, s32 digits, s32 flag);
void func_8005464C(s32 a, s32 b, s32 c);
void func_80054FFC(f32 x, f32 y, u32 c, u32 d, f32 scale, s32 flag);
void func_80056318(s32 player, s32 x, s32 y, f32 speed, f32 revs, f32 shift_revs, s32 gear);
void func_800583B8(s32 rank, s32 x, s32 y);
void func_80058464(s32 lap, s32 x, s32 y);
void func_80058530(s32 lap, s32 x, s32 y);
void func_80058614(s32 player, s32 x, s32 y);
void func_80058770(s32 player, s32 x, s32 y);
void func_80058C48(s32 a, s32 x, s32 y, f32 scale);
void func_80059564(s32 a, s32 x, s32 y, s32 d, f32 e);
void func_80059C2C(s32 player, s32 b, f32 scale, s32 x, s32 y);
void func_80066F84(s32 sound, f32 volume, s32 pitch, s32 pan, s32 unused);
void func_800717E0(s32 player);

/* Host seams. lambo_hud_anchor passes one enum hud_anchor request; the host
 * may append extended display-list commands through the shared cursor.
 * lambo_hud_blue_bar_removed returns nonzero when the decorative strip is
 * disabled. Neither receives a guest pointer. */
void lambo_hud_anchor(s32 request);
s32 lambo_hud_blue_bar_removed(void);

#endif
