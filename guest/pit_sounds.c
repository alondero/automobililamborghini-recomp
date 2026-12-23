#include "race_world.h"

/* Recovered USA pit-stop sounds and an unused camera path.
 *   func_8006ABD8  runtime 0x80069FD8  steps the camera path; not called
 *   func_8006AE7C  runtime 0x8006A27C  pitch of a car that pulls away; not called
 *   func_8006B320  runtime 0x8006A720  sound of a mistake in the pits
 * Evidence and contracts: docs/track-geometry-source.md. */

#define pit_byte(address, player) U8_AT((address) + (u32)(player))
#define pit_word(address, player) S32_AT((address) + (u32)(player) * 4)
#define pit_steps(player) pit_byte(0x8020fbd4u, player)
#define pit_finished(player) pit_byte(0x8020fbdcu, player)
#define LAST_STEP 4
#define retrace_count U32_AT(0x800a2d00u)

/* Keys of a camera path around the pit stop. The table has 37, but the count
 * next to it says 43. */
typedef struct {
    s32 time;
    f32 eye[3], target[3];  /* not read here */
    f32 roll;               /* half of an angle in degrees; 0 in every key */
} Key;
_Static_assert(sizeof(Key) == 0x20, "Key stride");
#define keys ((const Key *)0x8020f698u)
#define key_index(player) pit_word(0x8008c340u, player)
#define key_ticks(player) pit_word(0x8008c348u, player)
#define key_count(player) pit_word(0x8008c350u, player)
#define HOLD_TIME 222                           /* this key waits for the player */
#define PI_A F64_AT(0x8008ea80u)
#define FULL_TURN_A F64_AT(0x8008ea88u)         /* 360 */
#define PI_B F64_AT(0x8008ea90u)
#define FULL_TURN_B F64_AT(0x8008ea98u)

/* The engine of the car that pulls away. */
#define engine_state U32_AT(0x801e9eb0u)
#define engine_gear U32_AT(0x801e9eb4u)
#define engine_ticks U32_AT(0x80229c84u)
#define engine_sound S32_AT(0x80229c88u)
#define engine_pitch F32_AT(0x80229c8cu)
#define pitch_sent F32_AT(0x80229c90u)
#define pitch_step F32_AT(0x80229c94u)
#define pitch_after_shift F32_AT(0x80229c98u)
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

#define pit_sound U32_AT(0x80229c80u)
#define mistakes(player) (*(u32 *)(0x8020fbb8u + (u32)(player) * 4))    /* 1 to 6, then 1 again */

static f32 unsigned_to_float(u32 value) {
    f32 result = (f32)(s32)value;
    if ((s32)value < 0) result += 4294967296.0f;
    return result;
}

/* Steps to the next key when its time is over. The original then works out
 * the camera's up direction from the roll, but keeps nothing of it. */
__attribute__((noinline, section(".recomp_patch")))
void func_8006ABD8(s32 player) {
    const Key *key = &keys[key_index(player)];
    s32 duration = key[1].time - key[0].time;
    ++key_ticks(player);
    if (key_ticks(player) >= duration) {
        key_ticks(player) = 0;
        ++key_index(player);
        if (key_index(player) >= key_count(player) - 1) key_index(player) = 0;
        key = &keys[key_index(player)];
        duration = key[1].time - key[0].time;
    }
    const f32 progress = (f32)key_ticks(player) / (f32)duration;
    const f32 roll = (key[1].roll - key[0].roll) * progress + key[0].roll;
    func_80075730((f32)((f64)(roll * 2.0f) * PI_A / FULL_TURN_A));
    func_800758F0((f32)((f64)(roll * 2.0f) * PI_B / FULL_TURN_B));
    if (key->time == HOLD_TIME && pit_finished(player) == 0) {
        key_ticks(player) = 0;
        --key_index(player);
    }
}

/* Through the gears: the pitch rises more slowly in each one, and drops after a
 * shift. Before the start the engine settles to idle. */
static void drive(void) {
    if (engine_ticks < TICKS_BEFORE_START) {
        engine_pitch = engine_pitch - SETTLE_STEP;
        if (engine_pitch < IDLE_PITCH) {
            engine_gear = 1;
            engine_pitch = IDLE_PITCH;
            pitch_step = (f32)(FIRST_STEP / (f64)unsigned_to_float(engine_gear));
        }
        return;
    }
    engine_pitch = engine_pitch + pitch_step;
    if (!(TOP_PITCH < (f64)engine_pitch)) return;
    if (engine_gear == TOP_GEAR) {
        engine_pitch = TOP_PITCH_SINGLE;
        return;
    }
    ++engine_gear;
    pitch_after_shift = (f32)((f64)unsigned_to_float(engine_gear) * SHIFT_PITCH + 0.5);
    pitch_step = (f32)(DRIVE_STEP / (f64)unsigned_to_float(engine_gear));
    engine_state = ENGINE_SHIFT;
}

__attribute__((noinline, section(".recomp_patch")))
void func_8006AE7C(s32 player_argument) {
    const u32 player = (u8)player_argument;
    const u32 phase = retrace_count & 0x1ff;
    if (pit_steps(player) >= LAST_STEP && engine_ticks < TICKS_LIMIT) ++engine_ticks;
    /* A driver who waits revs the engine now and then. */
    if (phase >= 288 && phase < 305 && engine_state == ENGINE_DRIVE) engine_state = ENGINE_REV;
    switch (engine_state) {
    case ENGINE_OFF:
        return;
    case ENGINE_DRIVE:
        drive();
        break;
    case ENGINE_SHIFT:
        if (pitch_after_shift < engine_pitch) engine_pitch = (f32)((f64)engine_pitch - SHIFT_STEP);
        else engine_state = ENGINE_DRIVE;
        break;
    case ENGINE_REV:
        engine_pitch = (f32)((f64)engine_pitch + REV_STEP);
        if (engine_ticks >= TICKS_BEFORE_START) engine_state = ENGINE_DRIVE;
        if (0.8125f < engine_pitch) engine_state = ENGINE_REV_DOWN;
        break;
    case ENGINE_REV_DOWN:
        engine_pitch = (f32)((f64)engine_pitch - REV_DOWN_STEP);
        if (engine_ticks >= TICKS_BEFORE_START) engine_state = ENGINE_DRIVE;
        if (engine_pitch < IDLE_PITCH) {
            engine_pitch = IDLE_PITCH;
            engine_state = ENGINE_DRIVE;
        }
        break;
    }
    if (pitch_sent == engine_pitch) return;
    pitch_sent = engine_pitch;
    func_800671F8(engine_sound, SOUND_PITCH, engine_pitch, 0, 0);
}

/* Every second mistake has a sound, from a round of three. */
__attribute__((noinline, section(".recomp_patch")))
void func_8006B320(s32 player_argument) {
    const u32 player = (u8)player_argument;
    ++mistakes(player);
    if (mistakes(player) >= 7) mistakes(player) = 1;
    switch (mistakes(player)) {
    case 1: pit_sound = 0; break;
    case 2: pit_sound = 50; break;
    case 3: pit_sound = 0; break;
    case 4: pit_sound = 47; break;
    case 5: pit_sound = 0; break;
    case 6: pit_sound = 31; break;
    }
    if (pit_sound != 0) func_80066F84((s32)pit_sound, 0.5f, 24000, CENTER_PAN, 0);
}
