// Developer warp menu: jump straight to a race on any circuit without driving
// the menus.
//
// This file owns the request: it parses the options, checks the ranges and decides
// when the game can take it. guest/game_states.c starts the race. It stores the
// choices where the menus keep them, stops the sound and enters the race state, and
// the game's own race setup does the rest, so nothing about the race is invented.
//
// Trigger paths (both consumed on the game thread by lambo_warp_tick, at the start
// of a game update):
//   - Ctrl+Shift+1..6 (SDL keyboard, published from input_sample in main.cpp): warp to that
//     circuit as a 1-player single race with the current defaults below.
//   - LAMBO_WARP=circuit[:laps[:car[:players]]] (env, circuit 1-6): one-shot boot
//     warp, fired at the first frame the game is in a warpable state.

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lambo_log.h"
#include "recomp.h"
#include "lambo_vehicle.h"
#include "../guest/launch_request.h"

#define MODE_SINGLE_RACE 2

// The game's circuits are unnamed (menu shows "CIRCUIT" + a numbered map preview;
// ROM has no track-name strings), so the scene table mirrors that presentation.
// The basic/pro split is documented in docs/TRACK_INDEX.md, not in these labels —
// the labels feed runtime log output, and the basic/pro category is a doc concern.
static const char* const lambo_scene_table[6] = {
    "CIRCUIT 1", "CIRCUIT 2", "CIRCUIT 3", "CIRCUIT 4", "CIRCUIT 5", "CIRCUIT 6",
};

// Request packing: bit 31 = pending, bits 0-7 circuit (0-based), 8-15 laps,
// 16-23 car, 24-27 players. Published by the SDL main thread / env parse,
// exchanged to 0 by the game-thread tick.
static _Atomic uint32_t g_warp_request;
static _Atomic int g_warp_applied;
static _Atomic int g_warp_failed;
static _Atomic int g_warp_circuit;
static _Atomic int g_warp_laps;
static _Atomic int g_warp_car;
static _Atomic int g_warp_players;
static _Atomic int g_warp_mode;

int lambo_warp_env_applied(void) {
    return atomic_load_explicit(&g_warp_applied, memory_order_acquire);
}
int lambo_warp_env_failed(void) {
    return atomic_load_explicit(&g_warp_failed, memory_order_acquire);
}
int lambo_warp_env_circuit(void) {
    return atomic_load_explicit(&g_warp_circuit, memory_order_relaxed);
}
int lambo_warp_env_laps(void) {
    return atomic_load_explicit(&g_warp_laps, memory_order_relaxed);
}
int lambo_warp_env_car(void) {
    return atomic_load_explicit(&g_warp_car, memory_order_relaxed);
}
int lambo_warp_env_players(void) {
    return atomic_load_explicit(&g_warp_players, memory_order_relaxed);
}
int lambo_warp_env_mode(void) {
    return atomic_load_explicit(&g_warp_mode, memory_order_relaxed);
}
static int g_warp_options_parsed;
static int g_warp_options_valid = 1;
static int g_warp_mode_option = MODE_SINGLE_RACE;
static int g_warp_difficulty = -1;
static int g_wdc_course;

void lambo_wdc_select_course(int course, int mode);

static uint32_t pack_request(int circuit0, int laps, int car, int players) {
    return 0x80000000u | (uint32_t)(circuit0 & 0xFF) | ((uint32_t)(laps & 0xFF) << 8)
         | ((uint32_t)(car & 0xFF) << 16) | ((uint32_t)(players & 0xF) << 24);
}

// Hotkey entry point (called from main.cpp on the SDL thread). circuit0 = 0-based.
void lambo_warp_request(int circuit0) {
    if (circuit0 < 0 || circuit0 > 5) return;
    atomic_store_explicit(&g_warp_request, pack_request(circuit0, 3, 0, 1),
                          memory_order_relaxed);
}

// LAMBO_WARP=circuit[:laps[:car[:players]]], circuit 1-based to match the game UI.
static void parse_env_request(void) {
    const char* env = getenv("LAMBO_WARP");
    if (env == NULL || env[0] == '\0') return;
    int v[4] = { 0, 3, 0, 1 };
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", env);
    char* p = buf;
    for (int i = 0; i < 4 && p != NULL && *p != '\0'; i++) {
        v[i] = (int)strtol(p, NULL, 10);
        p = strchr(p, ':');
        if (p != NULL) p++;
    }
    if (v[0] < 1 || v[0] > 6) {
        atomic_store_explicit(&g_warp_failed, 1, memory_order_release);
        LAMBO_LOG("warp", "LAMBO_WARP=%s invalid: circuit must be 1-6\n", env);
        return;
    }
    if (v[2] < 0 || v[2] >= 24) {
        LAMBO_LOG("warp", "LAMBO_WARP=%s invalid: model must be 0-23\n", env);
        return;
    }
    atomic_store_explicit(&g_warp_request, pack_request(v[0] - 1, v[1], v[2], v[3]),
                          memory_order_relaxed);
}

// Environment options are process configuration, not per-frame state. Parse them
// once before looking at the atomic request so a bad difficulty cannot consume a
// valid request and leave the menu half-transitioned.
static void parse_env_options(void) {
    const char* mode = getenv("LAMBO_WARP_MODE");
    if (mode != NULL && mode[0] != '\0') {
        char* end = NULL;
        long value = strtol(mode, &end, 10);
        if (end == mode || *end != '\0' || value < -32768 || value > 32767) {
            LAMBO_LOG("warp", "LAMBO_WARP_MODE=%s invalid: expected an integer\n", mode);
            g_warp_options_valid = 0;
        } else {
            g_warp_mode_option = (int)value;
        }
    }

    const char* wdc = getenv("LAMBO_WDC_COURSE");
    if (wdc != NULL && wdc[0] != '\0') {
        char* end = NULL;
        long value = strtol(wdc, &end, 10);
        if (end == wdc || *end != '\0' || value < 1 || value > 58) {
            LAMBO_LOG("warp", "LAMBO_WDC_COURSE=%s invalid: expected an imported course number 1-58\n", wdc);
            g_warp_options_valid = 0;
        } else {
            g_wdc_course = (int)value;
        }
    }

    const char* difficulty = getenv("LAMBO_WARP_DIFFICULTY");
    if (difficulty != NULL) {
        if (strcmp(difficulty, "0") != 0 && strcmp(difficulty, "1") != 0) {
            LAMBO_LOG("warp", "LAMBO_WARP_DIFFICULTY must be 0 or 1\n");
            g_warp_options_valid = 0;
            atomic_store_explicit(&g_warp_failed, 1, memory_order_release);
        } else {
            g_warp_difficulty = difficulty[0] - '0';
        }
    }
}

// States a warp is allowed to fire from, mirroring where the ROM itself issues the
// state->7 write: 6 = menu (RACE action), 8 = in race (pause restart), and the
// attract flow states 3-5 (title/attract screens; the attract handoff enters its
// demo race the same way), and the results, whose states go on through the menus after
// them: 10 = race, 12 = championship, 16 = split screen. 7 (already loading), boot states
// 0-2, the setup of a state and the Controller Pak screens hold the request pending.
static int warpable(int state) {
    return (state >= 3 && state <= 8 && state != 7) || state == 10 || state == 12 || state == 16;
}

extern void lambo_slip_rumble_reset(void);

// The race that the guest is starting. Game thread only, like the one that waits.
static int g_launch[LAUNCH_OPTION_COUNT];
static int g_race[LAUNCH_OPTION_COUNT];
static int g_race_waiting;

// A race of the quick race page (src/lambo_quick_race.cpp), which has checked the choices.
// Course 0 is a circuit of the game.
void lambo_warp_race(const int* options, int course) {
    memcpy(g_race, options, sizeof g_race);
    g_race_waiting = 1;
    lambo_wdc_select_course(course, options[LAUNCH_MODE]);
}

// One enum launch_option, asked by the guest while it starts the race.
int lambo_warp_option(int option) {
    return option >= 0 && option < LAUNCH_OPTION_COUNT ? g_launch[option] : LAUNCH_KEEP;
}

// Called by lambo_frame_begin (src/lambo_frame_seams.cpp) on the game thread.
// Returns 1 when the guest must start the race that lambo_warp_option() describes.
int lambo_warp_tick(uint8_t* rdram) {
    if (!g_warp_options_parsed) {
        g_warp_options_parsed = 1;
        parse_env_options();
        parse_env_request();
    }
    if (g_race_waiting && warpable((int16_t)MEM_H(0, (gpr)(int32_t)LAMBO_GUEST_GAME_STATE_ADDR))) {
        g_race_waiting = 0;
        memcpy(g_launch, g_race, sizeof g_launch);
        lambo_slip_rumble_reset();
        return 1;
    }
    if (!g_warp_options_valid) return 0;
    uint32_t req = atomic_load_explicit(&g_warp_request, memory_order_relaxed);
    if (!(req & 0x80000000u)) return 0;

    int state = (int16_t)MEM_H(0, (gpr)(int32_t)LAMBO_GUEST_GAME_STATE_ADDR);
    if (!warpable(state)) return 0;
    if (!atomic_compare_exchange_strong_explicit(&g_warp_request, &req, 0,
                                                 memory_order_relaxed,
                                                 memory_order_relaxed)) {
        return 0;
    }

    lambo_slip_rumble_reset();
    int circuit0 = (int)(req & 0xFF);
    int laps     = (int)((req >> 8) & 0xFF);
    int car      = (int)((req >> 16) & 0xFF);
    int players  = (int)((req >> 24) & 0xF);
    if (players < 1) players = 1;
    if (players > 4) players = 4;
    if (players >= 3 && circuit0 > 2) circuit0 = 2;  // ROM offers 3 tracks to 3-4 players
    if (laps < 1) laps = 1;
    if (laps > 30) laps = 30;                        // menu lap range tops out at 30

    // The race mode selects what race setup builds: 2 = single race (LAP/RANK HUD),
    // 0 = time trial (PREVIOUS/RECORD/BEST-LAP HUD, no rank). Overridable for testing
    // the non-arcade HUD variants; defaults to single race.
    const int mode = g_warp_mode_option;
    // Regression override for the DIRECTION menu.
    const char* reverse = getenv("LAMBO_WARP_REVERSE");
    const int reversed = reverse && (strcmp(reverse, "0") == 0 || strcmp(reverse, "1") == 0)
        ? reverse[0] - '0' : LAUNCH_KEEP;

    // A request names one model, and the guest gives it to every requested player
    // rather than leave players 2-4 on their last menu choice. The difficulty stays
    // as it is unless a controlled run sets it.
    g_launch[LAUNCH_PLAYERS] = players;
    g_launch[LAUNCH_CIRCUIT] = circuit0;
    g_launch[LAUNCH_LAPS] = laps;
    g_launch[LAUNCH_MODEL] = car;
    g_launch[LAUNCH_MODE] = mode;
    g_launch[LAUNCH_DIFFICULTY] = g_warp_difficulty >= 0 ? g_warp_difficulty : LAUNCH_KEEP;
    g_launch[LAUNCH_REVERSED] = reversed;
    g_launch[LAUNCH_MANUAL] = LAUNCH_KEEP;
    if (g_wdc_course && circuit0 == 0) lambo_wdc_select_course(g_wdc_course, mode);

    atomic_store_explicit(&g_warp_circuit, circuit0 + 1, memory_order_relaxed);
    atomic_store_explicit(&g_warp_laps, laps, memory_order_relaxed);
    atomic_store_explicit(&g_warp_car, car, memory_order_relaxed);
    atomic_store_explicit(&g_warp_players, players, memory_order_relaxed);
    atomic_store_explicit(&g_warp_mode, mode, memory_order_relaxed);
    atomic_store_explicit(&g_warp_applied, 1, memory_order_release);

    const char* mode_name = mode == 0 ? "time trial" :
                            mode == MODE_SINGLE_RACE ? "single race" : "custom mode";
    LAMBO_LOG("warp", "%s: %s (mode %d), %d lap(s), car %d, %d player(s) (from state %d)\n",
            lambo_scene_table[circuit0], mode_name, mode, laps, car, players, state);
    return 1;
}
