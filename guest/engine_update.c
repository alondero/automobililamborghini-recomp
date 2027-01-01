#include "host_presentation.h"
#include "native_ticks.h"
#include "physics_rate.h"
#include "race_world.h"

/* Recovered USA engine and fuel update, runtime 0x8002562C..0x8002747C (ROM
 * 0x2622C..0x2807C). The vehicle updater calls it on the game thread once for
 * each car, with the car and channel in globals. One call runs the engine and
 * automatic gearbox, burns fuel, drives the engine sound, calls the physics
 * and movement bodies, then poses the wheels and scrolls the reflection.
 * Evidence and contracts: docs/engine-update-source.md. */

/* Constants stay at their ROM addresses. The original compiler emitted one
 * copy for every use, so equal values have separate names here. */
#define FREE_THROTTLE_PERCENT F64_AT(0x8008dc38u)   /* 0.01 */
#define THROTTLE_PERCENT F64_AT(0x8008dc40u)        /* 0.01 */
#define RATE_PER_SPEED F64_AT(0x8008dc48u)          /* 14.694 */
#define SPEED_SCALE F64_AT(0x8008dc50u)             /* 1.08 */
#define PLAYER_PITCH_BASE F64_AT(0x8008dc58u)       /* 0.1 */
#define COMPUTER_PITCH_BASE F64_AT(0x8008dc60u)     /* 0.1 */
#define TRAVEL_HEIGHT(wheel) F64_AT(0x8008dc68u + (wheel) * 8u) /* 0.00192, then 0.00195 */
#define ROLL_RATE(wheel) F64_AT(0x8008dc88u + (wheel) * 16u)    /* 0.00046 */
#define ROLL_DEGREES(wheel) F64_AT(0x8008dc90u + (wheel) * 16u) /* 164 */
#define sputter_ticks S16S(0x80089498u)

#define EMPTY_TANK 2.0
#define ENGINE_SOUND_BASE 62

/* Engine working values shared with the physics body. */
#define engine_torque S32_AT(0x800983b0u)
#define drive_force F32_AT(0x800983b4u)
#define pitch pitch_rate
#define wheel_steering steering_work
#define reflection_u S16_AT(0x80098390u)
#define reflection_v S16_AT(0x80098392u)

/* An empty tank fires on odd phases and cuts out on even ones. */
static s32 is_cutting_out(const Racer *racer) {
    return (f64)racer->fuel <= EMPTY_TANK && !(racer->sputter_phase & 1);
}

static void advance_sputter(Racer *racer) {
    if (!((f64)racer->fuel <= EMPTY_TANK)) return;
    if (racer->sputter_phase & 1) {
        racer->sputter_delay -= 1;
        if (racer->sputter_delay <= 0) {
            racer->sputter_phase += 1;
            if (racer->sputter_phase >= 33) racer->sputter_phase = 0;
            racer->sputter_delay = sputter_ticks[racer->sputter_phase];
        }
    } else {
        racer->sputter_delay -= 1;
        if (racer->sputter_delay <= 0) {
            racer->sputter_phase += 1;
            racer->sputter_delay = sputter_ticks[racer->sputter_phase];
        }
    }
}

/* Neutral, or clutch down: the engine gear_speed without load. */
static void rev_freely(Vehicle *vehicle, const Racer *racer) {
    if (vehicle->throttle_demand == 0 || is_cutting_out(racer)) {
        gear_speed = vehicle->engine_speed;
        gear_speed -= 400;
        if (gear_speed < engines[row].idle_speed) gear_speed = engines[row].idle_speed;
        vehicle->engine_speed = gear_speed;
    } else {
        gear_speed = vehicle->engine_speed;
        gear_limit = engines[row].top_speed;
        work = (f32)(gear_limit - gear_speed) / (f32)gear_limit * 1000.0f;
        work = (f32)((f64)work * ((f64)(f32)vehicle->throttle_demand * FREE_THROTTLE_PERCENT));
        gear_speed = (s16)(s32)((f32)gear_speed + work);
        if (gear_limit < gear_speed) gear_speed = gear_limit;
        vehicle->engine_speed = gear_speed;
        if (engines[row].idle_speed < gear_speed && vehicle->gear <= 0) vehicle->gear += 1;
    }
    drive_force = 0.0f;
}

static void shift_automatically(Vehicle *vehicle) {
    row = (s16)vehicle->category;
    if (gear_speed < engines[row].shift_speed - 2200 && vehicle->gear >= 3) vehicle->gear -= 1;
    if (gear_speed < engines[row].idle_speed + 1000 && vehicle->gear >= 2) vehicle->gear -= 1;
    if (engines[row].shift_speed + 50 < gear_speed && vehicle->gear < engines[row].top_gear) {
        /* Do not shift up while the driven wheels spin faster than the car. */
        work = (f32)((f64)vehicle->driven_rate / RATE_PER_SPEED * SPEED_SCALE);
        if (work - (f32)vehicle->speed < 5.0f) vehicle->gear += 1;
    }
}

/* In gear: wheel rate sets the gear_speed, and the torque curve sets the force. */
static void drive_wheels(Vehicle *vehicle, const Racer *racer) {
    s16 *curve;

    work = racer->pace_ratio * engines[row].final_ratio * engines[row].gear_ratio[vehicle->gear];
    work = work * vehicle->driven_rate;
    if (work < (f32)engines[row].idle_speed) gear_speed = engines[row].idle_speed;
    else gear_speed = (s16)(s32)work;
    curve = S16S(engines[row].torque_curve);
    if (is_cutting_out(racer)) {
        engine_torque = 0;
    } else {
        engine_torque = (s32)((f64)(f32)vehicle->throttle_demand * THROTTLE_PERCENT *
                              (f64)curve[gear_speed >> 6]);
    }
    if (work < (f32)engines[row].idle_speed) engine_torque = (s32)((f64)engine_torque * 0.5);
    if (50.0f < vehicle->driven_rate) {
        drive_force = (f32)(gear_speed * engine_torque) / vehicle->driven_rate;
    } else {
        drive_force = (f32)(gear_speed * engine_torque / 50);
    }
    if (vehicle->manual_gearbox == 0) shift_automatically(vehicle);
}

static void warn_low_fuel(Racer *racer) {
    racer->fuel_warning_delay -= 1;
    if (racer->fuel_warning_delay >= 0 || notice[now_channel] != 0) return;
    racer->fuel_warning_delay = 1200;
    racer->tire_warning_delay += 600;
    if ((f64)racer->fuel < 15.0) {
        play_sound(SOUND_LOW_FUEL, 0.5f, FULL_PITCH, CENTER_PAN, 0);
        notice[now_channel] = NOTICE_ALMOST_EMPTY;
    } else {
        notice[now_channel] = NOTICE_FUEL_LOW;
    }
    notice_ticks[now_channel] = 45;
}

static void burn_fuel(const Vehicle *vehicle, Racer *racer) {
    if (pit_stops_enabled == 0 || racer->status == RACER_FINISHED) return;
    work = engines[row].fuel_rate * ((f32)gear_speed / (f32)engines[row].top_speed);
    racer->fuel = racer->fuel - work;
    if ((f64)racer->fuel < EMPTY_TANK) racer->fuel = 2.0f;
    if (!((f64)racer->fuel < 30.0)) return;
    if (vehicle->channel < FIRST_COMPUTER_CHANNEL) {
        warn_low_fuel(racer);
        return;
    }
    /* Front-row computer cars stop earlier; long circuits need more. */
    work = 15.0f;
    work = work + (f32)racer->grid_rank;
    if (race_circuit >= 3) work = work + 1000.0f * engines[vehicle->category].fuel_rate;
    if (racer->fuel < work) racer->pit_wanted = 1;
}

static void sound_engine(const Vehicle *vehicle, Racer *racer) {
    scratch = (s16)(vehicle->channel - 1);
    if (scratch < 4) {
        scratch += ENGINE_SOUND_BASE;
        pitch = (f32)(1.5 / (f64)(8000 - engines[vehicle->category].idle_speed));
        pitch = (f32)((f64)((f32)gear_speed * pitch) + PLAYER_PITCH_BASE);
        change_sound(scratch, 3, pitch, 0x4650, 255);
        set_sound_echo(scratch, racer->in_tunnel != 0 ? 80 : 0);
    } else {
        pitch = (f32)(1.5 / (f64)(8000 - engines[vehicle->category].idle_speed));
        racer->engine_pitch = (f32)((f64)((f32)gear_speed * pitch) + COMPUTER_PITCH_BASE);
    }
}

static void next_part(void) {
    part_index = parts[part_index].next_part;
}

/* The four wheel parts take their height from wheels 0, 1, 3 and 2, but
 * turn_wheels() rolls the same parts with wheels 0 to 3 in order. Both orders
 * are the original's. */
static void set_wheel_heights(const Vehicle *vehicle) {
    static const u8 wheel_of_part[WHEELS] = {0, 1, 3, 2};
    u32 i;

    part_index = (s16)vehicle->first_part;
    for (i = 0; i < WHEELS; ++i) {
        if (i != 0) next_part();
        parts[part_index].height =
            (s16)(s32)((f64)vehicle->suspension_travel[wheel_of_part[i]] * TRAVEL_HEIGHT(i) + 30.0);
    }
}

static f64 roll_step(const Vehicle *vehicle, u32 wheel) {
    return (f64)(f32)vehicle->wheel_rate[wheel] * ROLL_RATE(wheel) * ROLL_DEGREES(wheel);
}

/* Whole degrees: a slow wheel would lose the fractions of its ticks. */
static f64 roll_of_tick(const Vehicle *vehicle, u32 wheel) {
#ifndef LAMBO_GUEST_VANILLA
    if (tick_shift != 0) return (f64)tick_share((s16)(s32)roll_step(vehicle, wheel));
#endif
    return roll_step(vehicle, wheel);
}

/* A computer's wheel turns once an update, and every step has to know from where. */
static s32 shows_steering(void) {
#ifndef LAMBO_GUEST_VANILLA
    if (tick_shift != 0 && ticking[now_vehicle].moves != CAR_IS_STEERED) return is_last_tick();
#endif
    return 1;
}

/* Every other wheel part is mirrored, so it rolls the other way. */
static void turn_wheels(const Vehicle *vehicle) {
    u32 i;

    part_index = (s16)vehicle->first_part;
    for (i = 0; i < WHEELS; ++i) {
        Part *part;
        if (i != 0) next_part();
        part = &parts[part_index];
        if (i & 1) part->roll_angle = (s16)(s32)((f64)part->roll_angle - roll_of_tick(vehicle, i));
        else part->roll_angle = (s16)(s32)((f64)part->roll_angle + roll_of_tick(vehicle, i));
        if (i == 0 && shows_steering()) part->steer_angle = (s16)(90 - wheel_steering);
        if (i == 1 && shows_steering()) part->steer_angle = (s16)(270 - wheel_steering);
    }
}

static void scroll_reflection(const Vehicle *vehicle) {
    Vehicle *reflection;

    second_index = vehicle->linked_object;
    reflection = &vehicles[second_index];
    reflection_u = reflection->texture_u;
    reflection_v = reflection->texture_v;
    near_x = tick_share_f32((f32)((f64)vehicle->velocity_x * 0.0625));
    near_z = tick_share_f32((f32)((f64)vehicle->velocity_z * 0.0625));
    sine = vehicle->facing_x;
    cosine = vehicle->facing_z;
    reflection_v = (s16)(s32)((f32)reflection_v + (near_z * cosine + near_x * sine));
    reflection_u = (s16)(s32)((f32)reflection_u - (near_x * cosine - near_z * sine));
    if (reflection_v >= 256) reflection_v -= 256;
    if (reflection_v < 0) reflection_v += 256;
    if (reflection_u >= 256) reflection_u -= 256;
    if (reflection_u < 0) reflection_u += 256;
    reflection->texture_u = reflection_u;
    reflection->texture_v = reflection_v;
}

/* Runs the physics and movement bodies, once in the original game. More steps
 * divide the same update; the engine, the driver and the contacts between cars
 * stay at one. The words return to zero, so a mod or a test that calls a body on
 * its own gets the original. */
static void take_steps(const Vehicle *vehicle, Racer *racer, s32 shift, s32 steps, s32 steps_after) {
    if (vehicle->channel < FIRST_COMPUTER_CHANNEL) {
        tuning_grip = lambo_physics_option(PHYSICS_GRIP);
        tuning_walls = lambo_physics_option(PHYSICS_GLANCING_WALLS);
    }
    physics_step_shift = shift;
    physics_steps_left = steps + steps_after;
    for (;;) {
        physics_steps_left -= 1;
        racer->sector = (s16)track_sector(now_vehicle, racer->sector, vehicle->position_x, vehicle->position_z);
        update_vehicle_physics(now_vehicle);
        move_vehicle(now_vehicle);
        if (physics_steps_left == steps_after) break;
    }
    physics_step_shift = 0;
    physics_steps_left = 0;
    tuning_grip = 0;
    tuning_walls = 0;
}

#ifndef LAMBO_GUEST_VANILLA
#define HELD_WORDS 6
/* The steps of one tick. Other cars move before this one's next tick, so what its steps
 * leave for each other is kept with the car. */
static void move_car_by_tick(const Vehicle *vehicle, Racer *racer) {
    const s32 shift = tick_step_shift - tick_shift;
    TickingCar *const car = &ticking[now_vehicle];
    s32 i;
    if (!is_first_tick())
        for (i = 0; i < HELD_WORDS; ++i) held_drive[i] = car->held[i];
    take_steps(vehicle, racer, tick_step_shift, 1 << shift, ((1 << tick_shift) - 1 - tick_number) << shift);
    for (i = 0; i < HELD_WORDS; ++i) car->held[i] = held_drive[i];
}
#endif

static void move_car(const Vehicle *vehicle, Racer *racer) {
#ifndef LAMBO_GUEST_VANILLA
    if (tick_shift != 0) {
        move_car_by_tick(vehicle, racer);
        return;
    }
#endif
    const s32 shift = lambo_physics_option(PHYSICS_STEP_SHIFT);
    take_steps(vehicle, racer, shift, 1 << shift, 0);
}

static void move_and_pose(Vehicle *vehicle, Racer *racer) {
    move_car(vehicle, racer);
    vehicle->light_scale = ground_brightness(now_channel);
    set_wheel_heights(vehicle);
    pose_car_on_ground(now_vehicle);
    /* With ticks, the shadow belongs to the picture; draw_tick() in game_flow.c. */
    if (tick_shift == 0) {
        row = vehicles[vehicle->linked_object].linked_object;
        block_index = vehicles[row].matrix_block;
        fit_shadow_to_ground(now_vehicle, block_index);
    }
    turn_wheels(vehicle);
    scroll_reflection(vehicle);
    if (is_last_tick()) lambo_physics_publish(now_vehicle);
}

__attribute__((section(".recomp_patch")))
void update_engine(void) {
    Vehicle *vehicle = &vehicles[now_vehicle];
    Racer *racer = &racers[now_channel];

    advance_sputter(racer);
    row = (s16)vehicle->category;
    if (vehicle->clutch != 0 || vehicle->gear == 0) rev_freely(vehicle, racer);
    else drive_wheels(vehicle, racer);
    vehicle->engine_speed = gear_speed;
    vehicle->torque = (s16)engine_torque;
    vehicle->wheel_force = drive_force;
    burn_fuel(vehicle, racer);
    sound_engine(vehicle, racer);

#ifndef LAMBO_GUEST_VANILLA
    if (tick_shift != 0) {
        if (ticking[now_vehicle].moves == CAR_RESTS) ticking[now_vehicle].moves = CAR_MOVES;
        ticking[now_vehicle].steering = wheel_steering;
    }
#endif
    move_and_pose(vehicle, racer);
}

#ifndef LAMBO_GUEST_VANILLA
void continue_engine(void) {
    if (ticking[now_vehicle].moves != CAR_IS_STEERED) wheel_steering = ticking[now_vehicle].steering;
    move_and_pose(&vehicles[now_vehicle], &racers[now_channel]);
}
#endif
