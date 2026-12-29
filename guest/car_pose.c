#include "race_world.h"

/* Recovered USA pose helpers, called from the game thread:
 *   turn_point_with_car  runtime 0x80036B80  turn local_x/y/z from car to world axes
 *   pose_car_on_ground  runtime 0x80036FC0  pitch and roll from the ground normal
 * Evidence and contracts: docs/race-helpers-source.md. */

/* Bits of turns: the sine and cosine pair to use instead of the angle. */
#define PAIR_PITCH 0x08
#define PAIR_FACING 0x10
#define PAIR_ROLL 0x20

/* Degrees times 64, less the fraction, to radians; one constant for each. */
#define YAW_RADIANS F64_AT(0x8008dfd0u)     /* 0.017453292 */
#define PITCH_RADIANS F64_AT(0x8008dfd8u)   /* 0.017453292 */
#define ROLL_RADIANS F64_AT(0x8008dfe0u)    /* 0.017453292 */
#define turned_y vector_y
#define upright tangent_y

static void set_turn(s32 use_pair, f32 pair_sine, f32 pair_cosine, s16 rotation, f64 radians) {
    if (use_pair) {
        sine = pair_sine;
        cosine = pair_cosine;
        return;
    }
    angle = (f32)((f64)(f32)(rotation >> 6) * radians);
    sine = sine_of(angle);
    cosine = cosine_of(angle);
}

__attribute__((section(".recomp_patch")))
void turn_point_with_car(s32 index) {
    const Vehicle *car = &vehicles[(s16)index];
    scratch = car->turns;
    set_turn(scratch & PAIR_FACING, car->facing_x, car->facing_z, car->rotation_y, YAW_RADIANS);
    wall_x = local_x * cosine + local_z * sine;
    wall_z = local_z * cosine - local_x * sine;
    set_turn(scratch & PAIR_PITCH, car->pitch_sin, car->pitch_cos, car->rotation_x, PITCH_RADIANS);
    local_z = wall_z * cosine + local_y * sine;
    turned_y = local_y * cosine - wall_z * sine;
    set_turn(scratch & PAIR_ROLL, car->roll_sin, car->roll_cos, car->rotation_z, ROLL_RADIANS);
    local_y = turned_y * cosine + wall_x * sine;
    local_x = wall_x * cosine - turned_y * sine;
}

__attribute__((section(".recomp_patch")))
void pose_car_on_ground(s32 index) {
    Vehicle *car = &vehicles[(s16)index];
    near_x = car->ground_normal_neg_x;
    near_y = car->ground_normal_y;
    near_z = car->ground_normal_z;
    car->turns |= PAIR_PITCH | PAIR_ROLL;
    upright = square_root(near_z * near_z + near_y * near_y);
    work = upright;
    if (work != 0.0f && near_z != 0.0f) {
        work = 1.0f / work;
        car->pitch_sin = near_z * work;
        car->pitch_cos = near_y * work;
        near_y = upright;
    } else {
        car->pitch_sin = 0.0f;
        car->pitch_cos = 1.0f;
    }
    work = square_root(near_x * near_x + near_y * near_y);
    if (work != 0.0f && near_x != 0.0f) {
        work = 1.0f / work;
        car->roll_sin = near_x * work;
        car->roll_cos = near_y * work;
    } else {
        car->roll_sin = 0.0f;
        car->roll_cos = 1.0f;
    }
}
