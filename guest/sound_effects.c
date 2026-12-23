#include "race_world.h"

/* Recovered USA sound-effect requests, runtime 0x800662B4..0x80066384
 * (func_80066EB4), 0x80066384..0x80066728 (play_sound, func_800670BC and
 * func_800671F8) and 0x800667A0..0x80066828 (func_800673A0). Every sound effect
 * of the game starts, changes and stops here, by its number.
 * Evidence and contracts: docs/engine-audio.md. */

#define sound_count U32_AT(0x8008c1a0u)
#define sound_slot(sound) S16_AT(0x8010e270u + (u32)(sound) * 2)
#define NO_SLOT (-1)

enum { STOPPED = 0, PLAYING = 1 };
enum { SET_PITCH = 1, SET_VOLUME = 2, SET_PAN = 4 };

/* The sound player works on one selected sound at a time. */
void func_80077310(u32 player, s32 slot);       /* free */
void func_80077360(u32 player);                 /* close the player */
void func_80077390(u32 player, s32 slot);       /* select */
s32 func_800773B0(u32 player);                  /* state */
void func_800773D0(u32 player, f32 pitch);
void func_80077430(u32 player, s32 echo);
void func_80077490(u32 player, s32 pan);
void func_800774F0(u32 player, s32 volume);
void func_80077550(u32 player);                 /* start */
void func_800775C0(u32 player, s32 microseconds);       /* start later */
void func_80077610(u32 player);                 /* stop */
s32 func_80067428(s32 sound);                   /* is it in use? */
void func_800673A0(s32 sound);

/* The port can make the engine sounds itself. It is told of every request the
 * cartridge accepts, and answers nonzero when the cartridge must stay silent. */
enum { ENGINE_START, ENGINE_CHANGE, ENGINE_STOP, ENGINE_START_LATER };
s32 lambo_engine_sound(s32 request, s32 sound, f32 pitch, s32 volume, s32 pan, s32 fields, s32 delay);
void lambo_engine_sound_reset(void);

static s32 select_sound(s32 sound) {
    if (sound_slot(sound) == NO_SLOT) return 0;
    func_80077390(sound_player_address, sound_slot(sound));
    return 1;
}

static s32 can_start(s32 sound) {
    if (sound_slot(sound) == NO_SLOT || effects_volume == 0) return 0;
    func_80077390(sound_player_address, sound_slot(sound));
    return func_800773B0(sound_player_address) == STOPPED;
}

static s16 scaled(s16 volume) {
    return (s16)(s32)((f64)(f32)volume * ((f64)(f32)effects_volume * 0.01));
}

/* The echo is off while the other values change. */
static void prepare(f32 pitch, s16 volume, u8 pan, u8 echo) {
    func_800773D0(sound_player_address, pitch);
    func_80077430(sound_player_address, 0);
    func_80077490(sound_player_address, pan);
    func_800774F0(sound_player_address, volume);
    func_80077430(sound_player_address, echo);
}

/* Starts a sound that is not in use. */
__attribute__((section(".recomp_patch")))
void func_80066F84(s32 sound, f32 pitch, s32 volume, s32 pan, s32 echo) {
    if (!can_start(sound)) return;
    if (lambo_engine_sound(ENGINE_START, sound, pitch, (s16)volume, (u8)pan, 0, 0)) volume = 0;
    prepare(pitch, scaled((s16)volume), (u8)pan, (u8)echo);
    func_80077550(sound_player_address);
}

/* Starts a sound after `microseconds`. */
__attribute__((section(".recomp_patch")))
void func_800670BC(s32 sound, f32 pitch, s32 volume, s32 pan, s32 echo, s32 microseconds) {
    if (!can_start(sound)) return;
    if (lambo_engine_sound(ENGINE_START_LATER, sound, pitch, (s16)volume, (u8)pan, 0, microseconds)) volume = 0;
    prepare(pitch, scaled((s16)volume), (u8)pan, (u8)echo);
    func_800775C0(sound_player_address, microseconds);
}

/* Changes the chosen fields of a sound that is playing. */
__attribute__((section(".recomp_patch")))
void func_800671F8(s32 sound, s32 fields, f32 pitch, s32 volume, s32 pan) {
    if (!select_sound(sound) || func_800773B0(sound_player_address) != PLAYING) return;
    if (lambo_engine_sound(ENGINE_CHANGE, sound, pitch, (s16)volume, (u8)pan, (u8)fields, 0)) volume = 0;
    if (fields & SET_PITCH) func_800773D0(sound_player_address, pitch);
    if (fields & SET_PAN) func_80077490(sound_player_address, (u8)pan);
    if (fields & SET_VOLUME) func_800774F0(sound_player_address, scaled((s16)volume));
}

__attribute__((noinline, section(".recomp_patch")))
void func_800673A0(s32 sound) {
    if (!select_sound(sound) || func_800773B0(sound_player_address) != PLAYING) return;
    lambo_engine_sound(ENGINE_STOP, sound, 0.0f, 0, 0, 0, 0);
    func_80077610(sound_player_address);
}

/* Stops every sound and closes the player. */
__attribute__((section(".recomp_patch")))
void func_80066EB4(void) {
    s32 sound;
    lambo_engine_sound_reset();
    if (sound_count == 0) return;
    for (sound = 0; (u32)sound < sound_count; ++sound)
        if (func_80067428(sound)) func_800673A0(sound);
    while (sound_count != 0) {
        --sound_count;
        func_80077310(sound_player_address, (s32)sound_count);
    }
    func_80077360(sound_player_address);
}
