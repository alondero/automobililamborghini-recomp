#include "display_list.h"
#include "native_ticks.h"

/* Recovered USA game state machine, run_game_state, runtime 0x80001CD0..
 * 0x800024F8 (ROM 0x28D0..0x30F8). The main loop calls it once per game update
 * on the game thread. Odd states open a screen and run its first update; even
 * states run the next ones. Each update then steps the screen fade, ends the
 * display list and submits the graphics task.
 * Evidence and contracts: docs/game-states-source.md. */

#define song music_track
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
#define ROUNDS 8

void stop_race_effects(void);                                   /* stops the sound effects */
void stop_used_race_sounds(void);
void set_up_logo_screen(void);
void draw_logo_screen(void);
void set_up_license_screen(void);
void draw_license_screen(void);
void set_up_main_menu(void);
void set_up_race_results(void);
void set_up_championship_statistics(void);
void set_up_split_results(void);
void draw_menu_screens(void);
void set_up_pak_screens(void);
void set_up_race(void);
void run_race_frame(void);
void restart_race(void);
void load_song(u32 source, u32 bank, u32 bank_end);     /* loads a song */
s32 start_music(s32 volume);                              /* starts it */
void stop_music(void);                                   /* stops it */
void set_music_volume(s32 volume);
void refresh_music(void);
void submit_graphics_task(void);
void finish_picture(void);

static void play_song_at_volume(f64 scale) {
    load_song(music_rom(song), SONG_BANK, SONG_BANK_END);
    scratch = (s16)(s32)((f64)(f32)track_volume[song] * ((f64)(f32)music_volume * scale));
    start_music(scratch);
    if (scratch == 0) stop_music();
}

static __attribute__((noinline)) void step_state(void) {
    if (game_state != STATE_RACE + RUNNING) stop_used_race_sounds();
    /* The copyright screen only loads the license text and waits. When the
     * port asks to skip it, open the title screen in this update instead; its
     * own setup loads the menu data, scene and timers. */
    if (game_state == STATE_TITLE && lambo_skip_copyright_screen()) {
        stop_music();
        race_circuit = 0;
        game_state = STATE_MENU;
    }
    switch (game_state) {
    case STATE_LOGO:
        stop_music();
        set_up_logo_screen();
        game_state = STATE_LOGO + RUNNING;
        /* fallthrough */
    case STATE_LOGO + RUNNING:
        draw_logo_screen();
        break;
    case STATE_TITLE:
        stop_music();
        set_up_license_screen();
        race_circuit = 0;
        game_state = STATE_TITLE + RUNNING;
        /* fallthrough */
    case STATE_TITLE + RUNNING:
        draw_license_screen();
        break;
    case STATE_MENU:
        set_up_main_menu();
        game_state = STATE_MENU + RUNNING;
        if (song != 0) {
            song = 0;
            play_song_at_volume(VOLUME_SCALE_5);
        }
        draw_menu_screens();
        break;
    case STATE_RACE:
        set_up_race();
        game_state = STATE_RACE + RUNNING;
        /* fallthrough */
    case STATE_RACE + RUNNING:
        run_race_frame();
        break;
    case STATE_RACE_RESULTS:
        set_up_race_results();
        game_state = STATE_RACE_RESULTS + RUNNING;
        song = 1;
        play_song_at_volume(VOLUME_SCALE_9);
        draw_menu_screens();
        break;
    case STATE_CHAMPIONSHIP_RESULTS:
        set_up_championship_statistics();
        game_state = STATE_CHAMPIONSHIP_RESULTS + RUNNING;
        song = 1;
        play_song_at_volume(VOLUME_SCALE_11);
        draw_menu_screens();
        break;
    case STATE_PAK:
        stop_music();
        set_up_pak_screens();
        game_state = STATE_PAK + RUNNING;
        draw_menu_screens();
        break;
    case STATE_SPLIT_RESULTS:
        set_up_split_results();
        game_state = STATE_SPLIT_RESULTS + RUNNING;
        song = 1;
        play_song_at_volume(VOLUME_SCALE_15);
        draw_menu_screens();
        break;
    case STATE_MENU + RUNNING:
    case STATE_RACE_RESULTS + RUNNING:
    case STATE_CHAMPIONSHIP_RESULTS + RUNNING:
    case STATE_PAK + RUNNING:
    case STATE_SPLIT_RESULTS + RUNNING:
        draw_menu_screens();
        break;
    }
}

/* The music fades with the screen, from the player's volume. The attract race
 * has a fixed volume. */
static void fade_music(void) {
    if (race_mode == MODE_DEMO)
        work = (f32)((f64)(f32)track_volume[song] * ((f64)fade_level * ATTRACT_FADE_SCALE) * ATTRACT_VOLUME);
    else
        work = (f32)((f64)(f32)track_volume[song] * ((f64)fade_level * FADE_SCALE) *
                     ((f64)(f32)music_volume * VOLUME_SCALE));
    set_music_volume((s32)work);
}

static __attribute__((noinline)) void step_fade(void) {
    if (fade_step == 0) return;
    if (fade_level < 255) {
        pipe_sync();
        draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);
        set_render_mode(0x0c1841c8u);
        set_combine(0xfffdf638u);
        draw_command(SET_PRIMITIVE_COLOR, (u32)(255 - fade_level) & 0xff);
        draw_command(FILL_RECTANGLE | 0x5003c0, 0);
    }
    if (!is_last_tick()) return;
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
            stop_music();
        } else {
            fade_music();
        }
    }
}

__attribute__((noinline)) void finish_picture(void) {
    step_fade();
    lambo_car_card();
    draw_command(FULL_SYNC, 0);
    draw_command(END_LIST, 0);
    submit_graphics_task();
}

/* Starts the race that the developer warp or the quick race page asks for, as the menu does: it stores
 * the players' choices, stops the sound and enters the race state. Race setup
 * then reads them. The circuit, laps and direction are those of round 0. */
static __attribute__((noinline)) void launch_race(void) {
    const s32 difficulty = lambo_launch_option(LAUNCH_DIFFICULTY);
    const s32 reversed = lambo_launch_option(LAUNCH_REVERSED);
    const s32 manual = lambo_launch_option(LAUNCH_MANUAL);
    if (difficulty != LAUNCH_KEEP) chosen_difficulty = (s16)difficulty;
    if (manual != LAUNCH_KEEP) chosen_manual_gearbox[0] = (s16)manual;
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
    stop_music();
    stop_race_effects();
    const s32 model = lambo_launch_option(LAUNCH_MODEL);
    for (s32 player = 0; player < player_count; ++player) chosen_models[player] = (s16)model;
    game_state = STATE_RACE;
}

/* The race state replaces the menu's assets while up to two of its frames may
 * still be queued for drawing. The main loop must keep receiving their
 * completion messages, so the update is skipped, not blocked. The original game
 * does not wait. docs/sky-panorama.md. */
static s32 must_wait_for_menu_frames(void) {
#ifdef LAMBO_GUEST_VANILLA
    return 0;
#else
    return game_state == STATE_RACE && tasks_in_flight > 0;
#endif
}

/* lambo_frame_run() can load a save state, which overwrites all guest RAM and
 * so this function's own stack frame. It therefore keeps no value across a call
 * and must save no register but the return address, which recompiled code does
 * not use. The steps stay out of line, and scripts/build_guest_patches.py turns the
 * frame pointer off, for that reason. */
__attribute__((section(".recomp_patch")))
void run_game_state(void) {
    const s32 order = lambo_frame_begin();
    if (order == FRAME_SKIP) return;
    if (order == FRAME_LAUNCH) launch_race();
    if (order == FRAME_RESTART) restart_race();
    if (must_wait_for_menu_frames()) return;
    lambo_frame_run();
    refresh_music();
    step_state();
#ifndef LAMBO_GUEST_VANILLA
    if (tick_number != 0) return;       /* continue_update() does the rest of this update */
#endif
    finish_picture();
    lambo_frame_end();
}

#ifndef LAMBO_GUEST_VANILLA
void continue_update(void) {
    run_race_tick();
    if (tick_number == 0) lambo_frame_end();
}
#endif
