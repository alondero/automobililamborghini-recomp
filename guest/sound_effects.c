#include "race_world.h"

/* Recovered USA sound-effect requests, runtime 0x800662B4..0x80066384
 * (shut_down_sounds), 0x80066384..0x80066728 (play_sound, play_sound_later and
 * change_sound) and 0x800667A0..0x80066828 (stop_sound). Every sound effect
 * of the game starts, changes and stops here, by its number.
 * Evidence and contracts: docs/engine-audio.md. */

#define sound_count U32_AT(0x8008c1a0u)
#define sound_slot(sound) S16_AT(0x8010e270u + (u32)(sound) * 2)
#define NO_SLOT (-1)

enum { STOPPED = 0, PLAYING = 1 };
enum { SET_PITCH = 1, SET_VOLUME = 2, SET_PAN = 4 };

/* The sound player works on one selected sound at a time. */
void free_sound(u32 player, s32 slot);       /* free */
void remove_effect_player(u32 player);                 /* close the player */
void select_player_sound(u32 player, s32 slot);       /* select */
s32 selected_sound_state(u32 player);                  /* state */
void set_selected_pitch(u32 player, f32 pitch);
void set_selected_echo(u32 player, s32 echo);
void set_selected_pan(u32 player, s32 pan);
void set_selected_volume(u32 player, s32 volume);
void play_selected_sound(u32 player);                 /* start */
void play_selected_sound_later(u32 player, s32 microseconds);       /* start later */
void stop_selected_sound(u32 player);                 /* stop */
s32 sound_in_use(s32 sound);                   /* is it in use? */
void stop_sound(s32 sound);

/* The port can make the engine sounds itself. It is told of every request the
 * cartridge accepts, and answers nonzero when the cartridge must stay silent. */
enum { ENGINE_START, ENGINE_CHANGE, ENGINE_STOP, ENGINE_START_LATER };

static s32 select_sound(s32 sound) {
    if (sound_slot(sound) == NO_SLOT) return 0;
    select_player_sound(sound_player_address, sound_slot(sound));
    return 1;
}

static s32 can_start(s32 sound) {
    if (sound_slot(sound) == NO_SLOT || effects_volume == 0) return 0;
    select_player_sound(sound_player_address, sound_slot(sound));
    return selected_sound_state(sound_player_address) == STOPPED;
}

static s16 scaled(s16 volume) {
    return (s16)(s32)((f64)(f32)volume * ((f64)(f32)effects_volume * 0.01));
}

/* The echo is off while the other values change. */
static void prepare(f32 pitch, s16 volume, u8 pan, u8 echo) {
    set_selected_pitch(sound_player_address, pitch);
    set_selected_echo(sound_player_address, 0);
    set_selected_pan(sound_player_address, pan);
    set_selected_volume(sound_player_address, volume);
    set_selected_echo(sound_player_address, echo);
}

/* Starts a sound that is not in use. */
__attribute__((section(".recomp_patch")))
void play_sound(s32 sound, f32 pitch, s32 volume, s32 pan, s32 echo) {
    if (!can_start(sound)) return;
    if (lambo_engine_sound(ENGINE_START, sound, pitch, (s16)volume, (u8)pan, 0, 0)) volume = 0;
    prepare(pitch, scaled((s16)volume), (u8)pan, (u8)echo);
    play_selected_sound(sound_player_address);
}

/* Starts a sound after `microseconds`. */
__attribute__((section(".recomp_patch")))
void play_sound_later(s32 sound, f32 pitch, s32 volume, s32 pan, s32 echo, s32 microseconds) {
    if (!can_start(sound)) return;
    if (lambo_engine_sound(ENGINE_START_LATER, sound, pitch, (s16)volume, (u8)pan, 0, microseconds)) volume = 0;
    prepare(pitch, scaled((s16)volume), (u8)pan, (u8)echo);
    play_selected_sound_later(sound_player_address, microseconds);
}

/* Changes the chosen fields of a sound that is playing. */
__attribute__((section(".recomp_patch")))
void change_sound(s32 sound, s32 fields, f32 pitch, s32 volume, s32 pan) {
    if (!select_sound(sound) || selected_sound_state(sound_player_address) != PLAYING) return;
    if (lambo_engine_sound(ENGINE_CHANGE, sound, pitch, (s16)volume, (u8)pan, (u8)fields, 0)) volume = 0;
    if (fields & SET_PITCH) set_selected_pitch(sound_player_address, pitch);
    if (fields & SET_PAN) set_selected_pan(sound_player_address, (u8)pan);
    if (fields & SET_VOLUME) set_selected_volume(sound_player_address, scaled((s16)volume));
}

__attribute__((noinline, section(".recomp_patch")))
void stop_sound(s32 sound) {
    if (!select_sound(sound) || selected_sound_state(sound_player_address) != PLAYING) return;
    lambo_engine_sound(ENGINE_STOP, sound, 0.0f, 0, 0, 0, 0);
    stop_selected_sound(sound_player_address);
}

/* Stops every sound and closes the player. */
__attribute__((section(".recomp_patch")))
void shut_down_sounds(void) {
    s32 sound;
    lambo_engine_sound_reset();
    if (sound_count == 0) return;
    for (sound = 0; (u32)sound < sound_count; ++sound)
        if (sound_in_use(sound)) stop_sound(sound);
    while (sound_count != 0) {
        --sound_count;
        free_sound(sound_player_address, (s32)sound_count);
    }
    remove_effect_player(sound_player_address);
}
