#ifndef LAMBO_GUEST_PIT_STOP_H
#define LAMBO_GUEST_PIT_STOP_H

#include "guest_globals.h"

/* USA guest layouts. These types are compiled for MIPS, never cast over host
 * RDRAM. Addresses live in symbols.ld; unknown fields retain neutral names. */

typedef struct {
    s16 frame;
    s16 speed;
    u8 unknown_04[20];
} PitAnimation;

typedef struct {
    u8 unknown_00[8];
    u8 authored;
    u8 displayed;
} PitTyrePart;

_Static_assert(sizeof(PitAnimation) == 0x18, "pit animation stride");

extern s8 pit_stage_index[2];
extern u8 pit_stage_order[];
extern s8 pit_entry_pending[2];
extern u8 pit_turning[2];
extern s32 pit_fuel[2], pit_pressure[2], pit_pressure_limit[2];
extern s16 pit_spill_ticks[2];
extern s32 pit_turns[2], pit_previous_turns[2], pit_direction_index[2];
extern s32 pit_directions[4];
extern u32 pit_turn_start[2];
extern s32 pit_sound;
extern u8 pit_tyres_fitted[2][4];
extern PitTyrePart* pit_tyre_parts[2][16];
extern PitAnimation pit_animation_a[2], pit_animation_b[2], pit_exit_animation[2];
extern u8 pit_model_a[2][0x3a8], pit_model_b[2][0x348];
extern float pit_front_tyre_values[][2], pit_rear_tyre_values[][2];

/* Existing game functions, named by the current recomp's symbol table. */
void func_800670BC(s32 sound, float volume, s32 pitch, s32 pan, s32 unused, s32 duration);
void func_800673A0(s32 sound);
s32 func_80067428(s32 sound);
void func_8006B320(u8 slot);

/* Host setting query. No game state or guest pointer crosses this interface. */
s32 lambo_get_automatic_pit_stops(void);

#endif
