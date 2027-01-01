// The developer warp's host half: when a request is taken, the ranges it is
// clamped to, and that it writes no guest memory. The guest half is tested by
// tests/test_race_launch.cpp.
#include "lambo_log.h"
#include "lambo_vehicle.h"
#include "recomp.h"
#include "../guest/launch_request.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

volatile int g_log_threshold = LAMBO_LEVEL_ERROR;
void lambo_log_write(LamboLogLevel level, const char* tag, const char* format, ...) {
    (void)level; (void)tag; (void)format;
}
void lambo_slip_rumble_reset(void) {}
static int course_selected;
static int last_course;
void lambo_wdc_select_course(int course, int mode) { (void)mode; last_course = course; ++course_selected; }

int lambo_warp_tick(uint8_t* rdram);
int lambo_warp_option(int option);
int lambo_warp_env_applied(void);
void lambo_warp_request(int circuit0);
void lambo_warp_race(const int* options, int course);

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); ++failures; \
} } while (0)

#ifdef _WIN32
#define SET_ENV(name, value) _putenv_s(name, value)
#else
#define SET_ENV(name, value) setenv(name, value, 1)
#endif

int main(void) {
    const size_t size = 8 * 1024 * 1024;
    uint8_t* rdram = calloc(1, size);
    uint8_t* expected = calloc(1, size);
    if (!rdram || !expected) return 1;
    const gpr state = (gpr)(int32_t)LAMBO_GUEST_GAME_STATE_ADDR;

    // Three players have three circuits, and the menu stops at 30 laps.
    SET_ENV("LAMBO_WARP", "5:99:7:3");
    SET_ENV("LAMBO_WARP_MODE", "0");
    SET_ENV("LAMBO_WARP_DIFFICULTY", "1");
    SET_ENV("LAMBO_WARP_REVERSE", "1");
    const int waiting[] = {0, 1, 2, 7, 9, -1};
    for (size_t i = 0; i < sizeof(waiting) / sizeof(waiting[0]); ++i) {
        MEM_H(0, state) = (int16_t)waiting[i];
        CHECK(lambo_warp_tick(rdram) == 0);
    }
    CHECK(lambo_warp_env_applied() == 0);
    MEM_H(0, state) = 6;
    memcpy(expected, rdram, size);
    CHECK(lambo_warp_tick(rdram) == 1);
    CHECK(lambo_warp_env_applied() == 1);
    CHECK(lambo_warp_option(LAUNCH_PLAYERS) == 3);
    CHECK(lambo_warp_option(LAUNCH_CIRCUIT) == 2);
    CHECK(lambo_warp_option(LAUNCH_LAPS) == 30);
    CHECK(lambo_warp_option(LAUNCH_MODEL) == 7);
    CHECK(lambo_warp_option(LAUNCH_MODE) == 0);
    CHECK(lambo_warp_option(LAUNCH_DIFFICULTY) == 1);
    CHECK(lambo_warp_option(LAUNCH_REVERSED) == 1);
    CHECK(lambo_warp_option(-1) == LAUNCH_KEEP);
    CHECK(lambo_warp_option(LAUNCH_OPTION_COUNT) == LAUNCH_KEEP);
    CHECK(lambo_warp_tick(rdram) == 0);     // a request is used once

    // The hotkey, from inside a race, with no direction set.
    SET_ENV("LAMBO_WARP_REVERSE", "");
    MEM_H(0, state) = 8;
    memcpy(expected, rdram, size);
    lambo_warp_request(6);
    CHECK(lambo_warp_tick(rdram) == 0);     // no such circuit
    lambo_warp_request(5);
    CHECK(lambo_warp_tick(rdram) == 1);
    CHECK(lambo_warp_option(LAUNCH_PLAYERS) == 1);
    CHECK(lambo_warp_option(LAUNCH_CIRCUIT) == 5);
    CHECK(lambo_warp_option(LAUNCH_LAPS) == 3);
    CHECK(lambo_warp_option(LAUNCH_MODEL) == 0);
    CHECK(lambo_warp_option(LAUNCH_REVERSED) == LAUNCH_KEEP);
    CHECK(memcmp(rdram, expected, size) == 0);
    CHECK(course_selected == 0);

    // The quick race page has checked its choices, and they arrive as they are.
    const int race[LAUNCH_OPTION_COUNT] = {1, 0, 12, 23, 2, 0, 0, 1};
    lambo_warp_race(race, 40);
    CHECK(course_selected == 1 && last_course == 40);
    MEM_H(0, state) = 7;
    CHECK(lambo_warp_tick(rdram) == 0);     // a race is loading
    MEM_H(0, state) = 5;
    CHECK(lambo_warp_tick(rdram) == 1);
    for (int i = 0; i < LAUNCH_OPTION_COUNT; ++i) CHECK(lambo_warp_option(i) == race[i]);
    CHECK(lambo_warp_tick(rdram) == 0);

    // The results keep their state while the player goes on to the menus. The screens of
    // the Controller Pak do not give way: they may be writing.
    const int held[] = {9, 11, 13, 14, 15, 17};
    const int open[] = {10, 12, 16};
    for (size_t i = 0; i < sizeof(open) / sizeof(open[0]); ++i) {
        lambo_warp_race(race, 0);
        for (size_t j = 0; j < sizeof(held) / sizeof(held[0]); ++j) {
            MEM_H(0, state) = (int16_t)held[j];
            CHECK(lambo_warp_tick(rdram) == 0);
        }
        MEM_H(0, state) = (int16_t)open[i];
        CHECK(lambo_warp_tick(rdram) == 1);
    }
    free(expected);
    free(rdram);
    if (failures) return 1;
    puts("PASS developer warp request");
    return 0;
}
