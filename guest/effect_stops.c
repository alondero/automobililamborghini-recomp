#include "race_world.h"

/* Recovered USA requests that silence the race.
 *   stop_effects_and_leave_race  runtime 0x80008290  stops everything and leaves for the menus
 *   stop_race_effects  runtime 0x800082CC  stops the race sounds and the motors
 *   stop_used_race_sounds  runtime 0x80008408  stops the race sounds outside a race
 * Evidence and contracts: docs/track-geometry-source.md. */

enum { STATE_RACE_LEFT = 5 };

/* Each player has one sound of the first four groups. */
enum {
    SOUND_ENGINE = 62, SOUND_NEAREST_CAR = 63, SOUND_PLAYER_B = 66, SOUND_PLAYER_C = 70,
    SOUND_PLAYER_D = 74, SOUND_FUEL_ONE = 46, SOUND_FUEL_TWO = 84,
};
#define PORTS 4
#define MOTOR_OFF 5

void stop_sound(s32 sound);                  /* stops a sound */
s32 sound_in_use(s32 sound);                   /* is it in use? */
void stop_music(void);                       /* stops the song */
void request_rumble(s32 port, s32 intensity);    /* sets a motor */
void stop_race_effects(void);

#define STOP __attribute__((noinline, section(".recomp_patch")))

STOP void stop_effects_and_leave_race(void) {
    stop_music();
    stop_race_effects();
    game_state = STATE_RACE_LEFT;
}

STOP void stop_race_effects(void) {
    counter = 0;
    do {
        stop_sound(counter + SOUND_ENGINE);
        stop_sound(counter + SOUND_PLAYER_B);
        stop_sound(counter + SOUND_PLAYER_D);
        stop_sound(counter + SOUND_PLAYER_C);
        ++counter;
    } while (counter < PORTS);
    if (nearest_sound != 0) {
        stop_sound(SOUND_NEAREST_CAR);
        nearest_sound = 0;
    }
    stop_sound(SOUND_FUEL_ONE);
    stop_sound(SOUND_FUEL_TWO);
    counter = 0;
    do {
        rumble_intensity(counter) = 0;
        rumble_ticks(counter) = 0;
        request_rumble(counter, MOTOR_OFF);
        ++counter;
    } while (counter < PORTS);
}

static void stop_if_used(s32 sound) {
    if (sound_in_use(sound) != 0) stop_sound(sound);
}

STOP void stop_used_race_sounds(void) {
    counter = 0;
    do {
        stop_if_used(counter + SOUND_ENGINE);
        stop_if_used(counter + SOUND_PLAYER_B);
        stop_if_used(counter + SOUND_PLAYER_D);
        stop_if_used(counter + SOUND_PLAYER_C);
        ++counter;
    } while (counter < PORTS);
    if (nearest_sound != 0) {
        stop_if_used(SOUND_NEAREST_CAR);
        nearest_sound = 0;
    }
    stop_if_used(SOUND_FUEL_ONE);
    stop_if_used(SOUND_FUEL_TWO);
}
