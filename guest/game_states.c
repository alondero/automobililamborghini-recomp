#include "display_list.h"

/* Recovered USA game state machine, func_800028D0, runtime 0x80001CD0..
 * 0x800024F8 (ROM 0x28D0..0x30F8). The main loop calls it once per game update
 * on the game thread. Odd states open a screen and run its first update; even
 * states run the next ones. Each update then steps the screen fade, ends the
 * display list and submits the graphics task.
 * Evidence and contracts: docs/game-states-source.md. */

#define song music_track
#define song_source(index) U32_AT(0x80088e20u + (u32)((s32)(index) * 4))
#define song_level(index) S16_AT(0x80088e3cu + (u32)((s32)(index) * 2))
#define VOLUME_SCALE_5 F64_AT(0x8008d650u)          /* 0.01 */
#define VOLUME_SCALE_9 F64_AT(0x8008d658u)          /* 0.01 */
#define VOLUME_SCALE_11 F64_AT(0x8008d660u)         /* 0.01 */
#define VOLUME_SCALE_15 F64_AT(0x8008d668u)         /* 0.01 */
#define FADE_SCALE F64_AT(0x8008d670u)              /* 0.00392157 */
#define VOLUME_SCALE F64_AT(0x8008d678u)            /* 0.01 */
#define ATTRACT_FADE_SCALE F64_AT(0x8008d680u)      /* 0.00392157 */
#define ATTRACT_VOLUME F64_AT(0x8008d688u)          /* 0.6 */
#define SONG_BANK 0x34cc60u
#define SONG_BANK_END 0x34f980u
#define ATTRACT_MODE 4
#define ROUNDS 8

enum {
    LOGO = 1, TITLE = 3, MENU = 5, RACE = 7, RACE_RESULT = 9, SEASON_RESULT = 11, RACE_MENU = 13, ENDING = 15,
    RUNNING = 1
};

void func_80008ECC(void);                                   /* stops the sound effects */
void func_80009008(void);
void func_80038520(void);
void func_80038598(void);
void func_80038794(void);
void func_80038818(void);
void func_80038BD8(void);
void func_80038C88(void);
void func_80038CD4(void);
void func_80038D20(void);
void func_80038D6C(void);
void func_8004DCC0(void);
void boot_pad_apply_calibration(void);
void func_800030F8(void);
void func_800674C0(u32 source, u32 bank, u32 bank_end);     /* loads a song */
s32 func_80067658(s32 volume);                              /* starts it */
void func_800676B4(void);                                   /* stops it */
void func_80067720(s32 volume);
void func_80006018(void);

static void play_song(f64 scale) {
    func_800674C0(song_source(song), SONG_BANK, SONG_BANK_END);
    scratch = (s16)(s32)((f64)(f32)song_level(song) * ((f64)(f32)music_volume * scale));
    func_80067658(scratch);
    if (scratch == 0) func_800676B4();
}

static __attribute__((noinline)) void step_state(void) {
    if (game_state != RACE + RUNNING) func_80009008();
    switch (game_state) {
    case LOGO:
        func_800676B4();
        func_80038520();
        game_state = LOGO + RUNNING;
        /* fallthrough */
    case LOGO + RUNNING:
        func_80038598();
        break;
    case TITLE:
        func_800676B4();
        func_80038794();
        race_circuit = 0;
        game_state = TITLE + RUNNING;
        /* fallthrough */
    case TITLE + RUNNING:
        func_80038818();
        break;
    case MENU:
        func_80038BD8();
        game_state = MENU + RUNNING;
        if (song != 0) {
            song = 0;
            play_song(VOLUME_SCALE_5);
        }
        func_80038D6C();
        break;
    case RACE:
        boot_pad_apply_calibration();
        game_state = RACE + RUNNING;
        /* fallthrough */
    case RACE + RUNNING:
        func_800030F8();
        break;
    case RACE_RESULT:
        func_80038C88();
        game_state = RACE_RESULT + RUNNING;
        song = 1;
        play_song(VOLUME_SCALE_9);
        func_80038D6C();
        break;
    case SEASON_RESULT:
        func_80038CD4();
        game_state = SEASON_RESULT + RUNNING;
        song = 1;
        play_song(VOLUME_SCALE_11);
        func_80038D6C();
        break;
    case RACE_MENU:
        func_800676B4();
        func_8004DCC0();
        game_state = RACE_MENU + RUNNING;
        func_80038D6C();
        break;
    case ENDING:
        func_80038D20();
        game_state = ENDING + RUNNING;
        song = 1;
        play_song(VOLUME_SCALE_15);
        func_80038D6C();
        break;
    case MENU + RUNNING:
    case RACE_RESULT + RUNNING:
    case SEASON_RESULT + RUNNING:
    case RACE_MENU + RUNNING:
    case ENDING + RUNNING:
        func_80038D6C();
        break;
    }
}

/* The music fades with the screen, from the player's volume. The attract race
 * has a fixed volume. */
static void fade_music(void) {
    if (race_mode == ATTRACT_MODE)
        work = (f32)((f64)(f32)song_level(song) * ((f64)fade_level * ATTRACT_FADE_SCALE) * ATTRACT_VOLUME);
    else
        work = (f32)((f64)(f32)song_level(song) * ((f64)fade_level * FADE_SCALE) *
                     ((f64)(f32)music_volume * VOLUME_SCALE));
    func_80067720((s32)work);
}

static __attribute__((noinline)) void step_fade(void) {
    if (fade_step == 0) return;
    if (fade_level < 255) {
        pipe_sync();
        draw_command(0xba001301u, 0);
        set_render_mode(0x0c1841c8u);
        set_combine(0xfffdf638u);
        draw_command(0xfa000000u, (u32)(255 - fade_level) & 0xff);
        draw_command(0xf65003c0u, 0);
    }
    if (fade_delay != 0) {
        --fade_delay;
    } else if (fade_step > 0) {
        fade_level = (s16)(fade_level + fade_step);
        if (fade_level >= 256) {
            fade_level = 255;
            fade_step = 0;
        }
    } else {
        fade_level = (s16)(fade_level + fade_step);
        if (fade_level < 0) {
            fade_level = 0;
            func_800676B4();
        } else {
            fade_music();
        }
    }
}

/* Starts the race that the developer warp asks for, as the menu does: it stores
 * the players' choices, stops the sound and enters the race state. Race setup
 * then reads them. The circuit, laps and direction are those of round 0. */
static __attribute__((noinline)) void launch_race(void) {
    const s32 difficulty = lambo_launch_option(LAUNCH_DIFFICULTY);
    const s32 reversed = lambo_launch_option(LAUNCH_REVERSED);
    if (difficulty != LAUNCH_KEEP) chosen_difficulty = (s16)difficulty;
    if (reversed != LAUNCH_KEEP) {
        race_reversed = (s16)reversed;
        for (s32 round = 0; round < ROUNDS; ++round) chosen_reversed[round] = (s16)reversed;
    }
    player_count = (s16)lambo_launch_option(LAUNCH_PLAYERS);
    viewport = 1;
    race_mode = (s16)lambo_launch_option(LAUNCH_MODE);
    race_round = 0;
    chosen_circuit[0] = (s16)lambo_launch_option(LAUNCH_CIRCUIT);
    chosen_laps[0] = (s16)lambo_launch_option(LAUNCH_LAPS);
    func_800676B4();
    func_80008ECC();
    const s32 model = lambo_launch_option(LAUNCH_MODEL);
    for (s32 player = 0; player < player_count; ++player) chosen_models[player] = (s16)model;
    game_state = RACE;
}

/* The race state replaces the menu's assets while up to two of its frames may
 * still be queued for drawing. The main loop must keep receiving their
 * completion messages, so the update is skipped, not blocked. The original game
 * does not wait. docs/sky-panorama.md. */
static s32 must_wait_for_menu_frames(void) {
#ifdef LAMBO_GUEST_VANILLA
    return 0;
#else
    return game_state == RACE && tasks_in_flight > 0;
#endif
}

/* lambo_frame_run() can load a save state, which overwrites all guest RAM and
 * so this function's own stack frame. It therefore keeps no value across a call
 * and must save no register but the return address, which recompiled code does
 * not use. The steps stay out of line, and scripts/build_guest_patches.py turns the
 * frame pointer off, for that reason. */
__attribute__((section(".recomp_patch")))
void func_800028D0(void) {
    const s32 order = lambo_frame_begin();
    if (order == FRAME_SKIP) return;
    if (order == FRAME_LAUNCH) launch_race();
    if (must_wait_for_menu_frames()) return;
    lambo_frame_run();
    step_state();
    step_fade();
    lambo_car_card();
    draw_command(0xe9000000u, 0);
    draw_command(0xb8000000u, 0);
    func_80006018();
    lambo_frame_end();
}
