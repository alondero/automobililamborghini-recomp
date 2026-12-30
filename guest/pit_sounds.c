#include "pit_state.h"
#include "race_world.h"
#include "rom_ranges.h"

/* Recovered USA pit-stop sounds and an unused camera path.
 *   step_unused_pit_camera  runtime 0x80069FD8  steps the camera path; not called
 *   unused_pull_away_pitch  runtime 0x8006A27C  pitch of a car that pulls away; not called
 *   play_pit_mistake_sound  runtime 0x8006A720  sound of a mistake in the pits
 * Evidence and contracts: docs/track-geometry-source.md. */

#define LAST_STEP 4

/* Keys of a camera path around the pit stop. The table has 37, but the count
 * next to it says 43. */
typedef struct {
    s32 time;
    f32 eye[3], target[3];  /* not read here */
    f32 roll;               /* half of an angle in degrees; 0 in every key */
} CameraKey;
_Static_assert(sizeof(CameraKey) == 0x20, "CameraKey stride");
#define camera_keys ((const CameraKey *)0x8020f698u)
#define HOLD_TIME 222                           /* this key waits for the player */
#define PI_A F64_AT(0x8008ea80u)
#define FULL_TURN_A F64_AT(0x8008ea88u)         /* 360 */
#define PI_B F64_AT(0x8008ea90u)
#define FULL_TURN_B F64_AT(0x8008ea98u)

/* The engine of the car that pulls away. */
#define engine_state U32_AT(MENU_OR_RACE_DATA)
#define engine_gear pit_table_word
#define engine_sound pit_voice
enum { ENGINE_OFF = 0, ENGINE_DRIVE = 1, ENGINE_SHIFT = 2, ENGINE_REV = 3, ENGINE_REV_DOWN = 4 };
#define TICKS_BEFORE_START 31
#define TICKS_LIMIT 126
#define TOP_GEAR 5
#define TOP_PITCH F64_AT(0x8008eaa0u)           /* 1.3 */
#define SHIFT_PITCH F64_AT(0x8008eaa8u)         /* 0.115 */
#define DRIVE_STEP F64_AT(0x8008eab0u)          /* 0.01 */
#define TOP_PITCH_SINGLE F32_AT(0x8008eab8u)    /* 1.3 */
#define SETTLE_STEP F32_AT(0x8008eabcu)         /* 0.01 */
#define FIRST_STEP F64_AT(0x8008eac0u)          /* 0.1 */
#define SHIFT_STEP F64_AT(0x8008eac8u)          /* 0.03 */
#define REV_STEP F64_AT(0x8008ead0u)            /* 0.1 */
#define REV_DOWN_STEP F64_AT(0x8008ead8u)       /* 0.1 */
#define IDLE_PITCH 0.5f
#define SOUND_PITCH 1


static f32 unsigned_to_float(u32 value) {
    f32 result = (f32)(s32)value;
    if ((s32)value < 0) result += 4294967296.0f;
    return result;
}

/* Steps to the next key when its time is over. The original then works out
 * the camera's up direction from the roll, but keeps nothing of it. */
__attribute__((noinline, section(".recomp_patch")))
void step_unused_pit_camera(s32 player) {
    const CameraKey *key = &camera_keys[pit_camera_key[player]];
    s32 duration = key[1].time - key[0].time;
    ++pit_camera_ticks[player];
    if (pit_camera_ticks[player] >= duration) {
        pit_camera_ticks[player] = 0;
        ++pit_camera_key[player];
        if (pit_camera_key[player] >= pit_camera_key_count[player] - 1) pit_camera_key[player] = 0;
        key = &camera_keys[pit_camera_key[player]];
        duration = key[1].time - key[0].time;
    }
    const f32 progress = (f32)pit_camera_ticks[player] / (f32)duration;
    const f32 roll = (key[1].roll - key[0].roll) * progress + key[0].roll;
    sine_of((f32)((f64)(roll * 2.0f) * PI_A / FULL_TURN_A));
    cosine_of((f32)((f64)(roll * 2.0f) * PI_B / FULL_TURN_B));
    if (key->time == HOLD_TIME && pit_finished[player] == 0) {
        pit_camera_ticks[player] = 0;
        --pit_camera_key[player];
    }
}

/* Through the gears: the pitch rises more slowly in each one, and drops after a
 * shift. Before the start the engine settles to idle. */
static void drive(void) {
    if (pit_engine_ticks < TICKS_BEFORE_START) {
        pit_engine_pitch = pit_engine_pitch - SETTLE_STEP;
        if (pit_engine_pitch < IDLE_PITCH) {
            engine_gear = 1;
            pit_engine_pitch = IDLE_PITCH;
            pit_engine_pitch_step = (f32)(FIRST_STEP / (f64)unsigned_to_float(engine_gear));
        }
        return;
    }
    pit_engine_pitch = pit_engine_pitch + pit_engine_pitch_step;
    if (!(TOP_PITCH < (f64)pit_engine_pitch)) return;
    if (engine_gear == TOP_GEAR) {
        pit_engine_pitch = TOP_PITCH_SINGLE;
        return;
    }
    ++engine_gear;
    pit_engine_pitch_after_shift = (f32)((f64)unsigned_to_float(engine_gear) * SHIFT_PITCH + 0.5);
    pit_engine_pitch_step = (f32)(DRIVE_STEP / (f64)unsigned_to_float(engine_gear));
    engine_state = ENGINE_SHIFT;
}

__attribute__((noinline, section(".recomp_patch")))
void unused_pull_away_pitch(s32 player_argument) {
    const u32 player = (u8)player_argument;
    const u32 phase = game_tick & 0x1ff;
    if (pit_steps_done[player] >= LAST_STEP && pit_engine_ticks < TICKS_LIMIT) ++pit_engine_ticks;
    /* A driver who waits revs the engine now and then. */
    if (phase >= 288 && phase < 305 && engine_state == ENGINE_DRIVE) engine_state = ENGINE_REV;
    switch (engine_state) {
    case ENGINE_OFF:
        return;
    case ENGINE_DRIVE:
        drive();
        break;
    case ENGINE_SHIFT:
        if (pit_engine_pitch_after_shift < pit_engine_pitch) pit_engine_pitch = (f32)((f64)pit_engine_pitch - SHIFT_STEP);
        else engine_state = ENGINE_DRIVE;
        break;
    case ENGINE_REV:
        pit_engine_pitch = (f32)((f64)pit_engine_pitch + REV_STEP);
        if (pit_engine_ticks >= TICKS_BEFORE_START) engine_state = ENGINE_DRIVE;
        if (0.8125f < pit_engine_pitch) engine_state = ENGINE_REV_DOWN;
        break;
    case ENGINE_REV_DOWN:
        pit_engine_pitch = (f32)((f64)pit_engine_pitch - REV_DOWN_STEP);
        if (pit_engine_ticks >= TICKS_BEFORE_START) engine_state = ENGINE_DRIVE;
        if (pit_engine_pitch < IDLE_PITCH) {
            pit_engine_pitch = IDLE_PITCH;
            engine_state = ENGINE_DRIVE;
        }
        break;
    }
    if (pit_engine_pitch_sent == pit_engine_pitch) return;
    pit_engine_pitch_sent = pit_engine_pitch;
    change_sound(engine_sound, SOUND_PITCH, pit_engine_pitch, 0, 0);
}

/* Every second mistake has a sound, from a round of three. */
__attribute__((noinline, section(".recomp_patch")))
void play_pit_mistake_sound(s32 player_argument) {
    const u32 player = (u8)player_argument;
    ++pit_mistakes[player];
    if (pit_mistakes[player] >= 7) pit_mistakes[player] = 1;
    switch (pit_mistakes[player]) {
    case 1: pit_sound = 0; break;
    case 2: pit_sound = 50; break;
    case 3: pit_sound = 0; break;
    case 4: pit_sound = 47; break;
    case 5: pit_sound = 0; break;
    case 6: pit_sound = 31; break;
    }
    if (pit_sound != 0) play_sound(pit_sound, 0.5f, 24000, CENTER_PAN, 0);
}
