#include "race_world.h"

/* Recovered USA requests that silence the race.
 *   func_80008E90  runtime 0x80008290  stops everything and leaves for the menus
 *   func_80008ECC  runtime 0x800082CC  stops the race sounds and the motors
 *   func_80009008  runtime 0x80008408  stops the race sounds outside a race
 * Evidence and contracts: docs/track-geometry-source.md. */

#define game_state S16_AT(0x800ce6acu)
enum { STATE_RACE_LEFT = 5 };
#define nearest_car_sound S16_AT(0x800a2bf4u)   /* hold counter; 0 when it may start */

/* Each player has one sound of the first four groups. */
enum {
    SOUND_ENGINE = 62, SOUND_NEAREST_CAR = 63, SOUND_PLAYER_B = 66, SOUND_PLAYER_C = 70,
    SOUND_PLAYER_D = 74, SOUND_FUEL_ONE = 46, SOUND_FUEL_TWO = 84,
};
#define PORTS 4
#define MOTOR_OFF 5

void func_800673A0(s32 sound);                  /* stops a sound */
s32 func_80067428(s32 sound);                   /* is it in use? */
void func_800676B4(void);                       /* stops the song */
void func_8006A8B4(s32 port, s32 intensity);    /* sets a motor */
void func_80008ECC(void);

#define STOP __attribute__((noinline, section(".recomp_patch")))

STOP void func_80008E90(void) {
    func_800676B4();
    func_80008ECC();
    game_state = STATE_RACE_LEFT;
}

STOP void func_80008ECC(void) {
    counter = 0;
    do {
        func_800673A0(counter + SOUND_ENGINE);
        func_800673A0(counter + SOUND_PLAYER_B);
        func_800673A0(counter + SOUND_PLAYER_D);
        func_800673A0(counter + SOUND_PLAYER_C);
        ++counter;
    } while (counter < PORTS);
    if (nearest_car_sound != 0) {
        func_800673A0(SOUND_NEAREST_CAR);
        nearest_car_sound = 0;
    }
    func_800673A0(SOUND_FUEL_ONE);
    func_800673A0(SOUND_FUEL_TWO);
    counter = 0;
    do {
        rumble_intensity(counter) = 0;
        rumble_ticks(counter) = 0;
        func_8006A8B4(counter, MOTOR_OFF);
        ++counter;
    } while (counter < PORTS);
}

static void stop_if_used(s32 sound) {
    if (func_80067428(sound) != 0) func_800673A0(sound);
}

STOP void func_80009008(void) {
    counter = 0;
    do {
        stop_if_used(counter + SOUND_ENGINE);
        stop_if_used(counter + SOUND_PLAYER_B);
        stop_if_used(counter + SOUND_PLAYER_D);
        stop_if_used(counter + SOUND_PLAYER_C);
        ++counter;
    } while (counter < PORTS);
    if (nearest_car_sound != 0) {
        stop_if_used(SOUND_NEAREST_CAR);
        nearest_car_sound = 0;
    }
    stop_if_used(SOUND_FUEL_ONE);
    stop_if_used(SOUND_FUEL_TWO);
}
