#ifndef LAMBO_GUEST_PIT_STOP_H
#define LAMBO_GUEST_PIT_STOP_H

#include "pit_state.h"
#include "race_world.h"

/* Existing game functions, named by the current recomp's symbol table. */
void play_sound_later(s32 sound, float volume, s32 pitch, s32 pan, s32 unused, s32 duration);
void stop_sound(s32 sound);
s32 sound_in_use(s32 sound);
void play_pit_mistake_sound(u8 slot);

#endif
