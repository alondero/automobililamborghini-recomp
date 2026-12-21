#include "vehicle_physics.h"

/* Recovered USA vehicle physics body, runtime 0x8001E01C..0x80024AC0 (ROM
 * 0x1EC1C..0x256C0). func_8002622C calls it on the game thread with one
 * vehicle index. One call distributes load, moves the suspension, resolves
 * the two steered and the two driven wheels, applies tire wear, tire sounds,
 * smoke and rumble, and integrates yaw and velocity.
 *
 * Wheel velocity is measured in the world frame and split into rolling speed
 * and sideways slip; the tire removes at most `grip` of the slip. Float and
 * double steps, signed-halfword narrowing and scratch stores follow the
 * original. Evidence and contracts: docs/vehicle-physics-source.md. */

static f32 length_squared(f32 x, f32 y, f32 z) {
    return x * x + y * y + z * z;
}

static f32 dot(f32 ax, f32 ay, f32 az, f32 bx, f32 by, f32 bz) {
    return ax * bx + ay * by + az * bz;
}

static s32 is_player(const Vehicle *vehicle) {
    return vehicle->channel < 5;
}

/* Front/rear and left/right weight shares from the leaning ground normal and
 * the previous update's velocity change. */
static void distribute_load(Vehicle *vehicle) {
    tangent_x = (f32)((f64)vehicle->field_78 + (f64)vehicle->field_20 * LEAN_X);
    tangent_z = (f32)((f64)vehicle->field_80 + (f64)vehicle->field_28 * LEAN_Z);
    tangent_y = (f32)((f64)vehicle->field_7c + (f64)vehicle->field_24 * LEAN_Y);
    facing_x = vehicle->field_40;
    facing_z = vehicle->field_44;
    tangent_y = tangent_y * tangent_y;
    wheel_z = (f32)((f64)(tangent_x * facing_x + tangent_z * facing_z) * 2.25);
    work = func_80075720(wheel_z * wheel_z + tangent_y);
    work_cos = wheel_z / work;
    wheel_x = tangent_x * facing_z - tangent_z * facing_x;
    work = func_80075720(wheel_x * wheel_x + tangent_y);
    work_sin = wheel_x / work;
    work_cos = work_cos * 16384.0f;
    front_load = 16384.0f + work_cos;
    rear_load = 16384.0f - work_cos;
    work = (f32)((f64)front_load * 0.5);
    load_share = work * work_sin + work;
    vehicle->wheel_load[0] = (s16)(s32)load_share;
    vehicle->wheel_load[1] = (s16)(s32)(front_load - load_share);
    work = (f32)((f64)rear_load * 0.5);
    load_share = work * work_sin + work;
    vehicle->wheel_load[3] = (s16)(s32)load_share;
    vehicle->wheel_load[2] = (s16)(s32)(rear_load - load_share);
}

/* Hitting the bump stop hard shakes the player's controller. The channel less
 * one replaces the contact flags held in scratch_half, so after a player's
 * bump the remaining wheels of this update move as if airborne. That is the
 * original behavior. */
static void bump_stop_rumble(Vehicle *vehicle) {
    if ((f64)work < -0.5 && racers[current_channel].status != 1) {
        scratch_half = (s16)(vehicle->channel - 1);
        if (scratch_half < 4) {
            if (rumble_intensity(scratch_half) < 50) rumble_intensity(scratch_half) = 50;
            rumble_ticks(scratch_half) += 5;
        }
    }
}

static void update_suspension(Vehicle *vehicle) {
    scratch_half = (s16)vehicle->contact_flags;
    wheel = 0;
    contact_bit = 0x10;
    do {
        work = (f32)((f64)(vehicle->suspension_travel[wheel] * 0x100 + 0x140000) * TRAVEL_SCALE);
        load = (f32)((f64)vehicle->wheel_load[wheel] * LOAD_SCALE);
        travel_rate = vehicle->suspension_rate[wheel];
        if (scratch_half & contact_bit) {
            work_b = (f32)((f64)(-3.0f * load) * 1.75);
            work = (work_b + work) / load;
            travel_rate = (f32)((f64)travel_rate - (f64)travel_rate * DAMPING_GROUND);
        } else {
            work = work / load;
            travel_rate = (f32)((f64)travel_rate - (f64)travel_rate * DAMPING_AIR);
        }
        if ((f64)work < 0.5 && -0.5 < (f64)work) {
            work = 0.0f;
        } else {
            if (3.0 < (f64)work) work = 3.0f;
            if ((f64)work < -3.0) work = -3.0f;
        }
        work = travel_rate - work;
        if ((f64)work < 2.0 && -2.0 < (f64)work) {
            work = 0.0f;
        } else {
            if (40.0 < (f64)work) work = 40.0f;
            if ((f64)work < -40.0) work = -40.0f;
        }
        work_b = (f32)vehicle->suspension_travel[wheel] + work * 512.0f;
        if (6144.0f < work_b) {
            work_b = 6144.0f;
            work = (f32)((f64)work * BUMP_STOP_BOUNCE);
            bump_stop_rumble(vehicle);
        }
        if (work_b < -6144.0f) {
            work_b = -6144.0f;
            work = (f32)((f64)work * DROOP_STOP_BOUNCE);
        }
        vehicle->suspension_rate[wheel] = work;
        vehicle->suspension_travel[wheel] = (s16)(s32)work_b;
        ++wheel;
        contact_bit *= 2;
    } while (wheel != WHEELS);
}

/* Remove the part of the velocity along the ground normal and apply a small
 * drag to the rest. integrate_velocity adds the normal part back. */
static void split_velocity(Vehicle *vehicle) {
    normal_x = -vehicle->field_20;
    normal_y = vehicle->field_24;
    normal_z = vehicle->field_28;
    plane_x = start_x = vehicle->velocity_x;
    plane_y = start_y = vehicle->velocity_y;
    plane_z = start_z = vehicle->velocity_z;
    work = dot(plane_x, plane_y, plane_z, normal_x, normal_y, normal_z);
    lift_x = normal_x * work;
    lift_y = normal_y * work;
    lift_z = normal_z * work;
    plane_x = plane_x - lift_x;
    plane_y = plane_y - lift_y;
    plane_z = plane_z - lift_z;
    work = length_squared(plane_x, plane_y, plane_z);
    if (REST_SPEED_SQUARED <= (f64)work) {
        plane_x = (f32)((f64)plane_x - (f64)plane_x * DRAG_X);
        plane_y = (f32)((f64)plane_y - (f64)plane_y * DRAG_Y);
        plane_z = (f32)((f64)plane_z - (f64)plane_z * DRAG_Z);
    } else {
        plane_z = 0.0f;
        plane_y = 0.0f;
        plane_x = 0.0f;
    }
}

static void face_forward(s16 car) {
    local_x = 0.0f;
    local_y = 0.0f;
    local_z = 1.0f;
    func_80037780(car);
}

/* Place the current wheel around the car and derive its yaw velocity:
 * tangent = radial x normal, and yaw_sin / yaw_cos is the turn per update. */
static void place_wheel(s16 car, Vehicle *vehicle, s32 grounded) {
    f32 unit;
    engine_row = (s16)vehicle->category;
    local_x = wheel_offset_x[wheel];
    local_y = 0.0f;
    local_z = wheel_offset_z[wheel];
    work_b = func_80075720(local_x * local_x + local_z * local_z);
    func_80037780(car);
    if (grounded) {
        wheels[wheel].offset_x = local_x;
        wheels[wheel].offset_y = local_y;
        wheels[wheel].offset_z = local_z;
    }
    work = 1.0f / func_80075720(length_squared(local_x, local_y, local_z));
    unit = local_x * work;
    local_x = unit;
    wheels[wheel].radial_x = unit;
    unit = local_y * work;
    local_y = unit;
    wheels[wheel].radial_y = unit;
    unit = local_z * work;
    local_z = unit;
    wheels[wheel].radial_z = unit;
    tangent_x = local_z * normal_y - local_y * normal_z;
    wheels[wheel].side_x = tangent_x;
    tangent_y = local_x * normal_z - local_z * normal_x;
    wheels[wheel].side_y = tangent_y;
    tangent_z = local_y * normal_x - local_x * normal_y;
    wheels[wheel].side_z = tangent_z;
    work_sin = vehicle->yaw_sin;
    work_cos = vehicle->yaw_cos;
    work = (-work_b / work_cos) * work_sin;
    wheel_x = work * tangent_x;
    wheel_y = work * tangent_y;
    wheel_z = work * tangent_z;
}

static void add_plane_velocity(void) {
    wheel_x = plane_x + wheel_x;
    wheel_y = plane_y + wheel_y;
    wheel_z = plane_z + wheel_z;
}

static void measure_roll(void) {
    roll_speed = dot(wheel_x, wheel_y, wheel_z, rolling_x, rolling_y, rolling_z);
}

static void store_wheel_velocity(void) {
    wheels[wheel].side_speed = dot(wheel_x, wheel_y, wheel_z, tangent_x, tangent_y, tangent_z);
    wheels[wheel].radial_speed = dot(wheel_x, wheel_y, wheel_z, local_x, local_y, local_z);
}

/* Slot numbers are signed: a channel below 1 reaches before the table, as in
 * the original. */
static void select_player(const Vehicle *vehicle) {
    slot = (s16)(vehicle->channel - 1);
}

static void stop_tire_sound(s32 playing) {
    slot = (s16)(slot * 4 + wheel);
    if (tire_sounds[slot] == playing) tire_sounds[slot] = (s16)(playing + 1);
}

/* An airborne wheel advances either playing sound to its stop state. */
static void stop_airborne_sound(void) {
    slot = (s16)(slot * 4 + wheel);
    if (tire_sounds[slot] == TIRE_SLIDE_ON || tire_sounds[slot] == TIRE_SPIN_ON) {
        tire_sounds[slot] += 1;
    }
}

/* Sounds only play on surface 0. Sound constants pair start and playing. */
static void start_tire_sound(const Vehicle *vehicle, s32 start, s32 playing) {
    slot = (s16)((vehicle->channel - 1) * 4 + wheel);
    if (vehicle->wheel_surface[wheel] == 0) {
        if (tire_sounds[slot] == TIRE_SILENT) tire_sounds[slot] = (s16)start;
    } else if (tire_sounds[slot] == playing) {
        tire_sounds[slot] = (s16)(playing + 1);
    }
}

static void end_slide(const Vehicle *vehicle, f64 quiet) {
    select_player(vehicle);
    if (slot < 4) {
        racers[current_channel].slide_surface[wheel] = -1;
        if ((f64)work < quiet) stop_tire_sound(TIRE_SLIDE_ON);
    }
}

static void emit_smoke(const Vehicle *vehicle) {
    slot = func_800139DC(current_channel, 0, 0, 1, 0,
                         (s32)(wheels[wheel].offset_x + vehicle->position_x),
                         (s32)(wheels[wheel].offset_y + vehicle->position_y - 5.0f),
                         (s32)(wheels[wheel].offset_z + vehicle->position_z),
                         1.0f, 1.0f, 1.0f);
    smoke_slot(current_channel, slot)->surface = vehicle->wheel_surface[wheel];
}

/* Wear down to a difficulty-dependent share of the new value. Players get a
 * worn-tire notice and sound; computer cars get field_52. */
static void wear_tire(Vehicle *vehicle, f32 loss, f32 fresh, f64 warning, f64 worn) {
    work_c = vehicle->tire_grip[wheel] - loss;
    work_b = fresh;
    if (work_c < tire_floor[race_difficulty] * work_b) {
        work_c = tire_floor[race_difficulty] * work_b;
    }
    if (is_player(vehicle)) {
        if ((f64)work_c < (f64)work_b * warning) {
            racers[current_channel].tire_warning_delay -= 1;
            if (racers[current_channel].tire_warning_delay < 0 && D_800986AE[current_channel] == 0) {
                racers[current_channel].tire_warning_delay = 4800;
                racers[current_channel].field_56 += 150;
                D_800986AE[current_channel] = NOTICE_WORN_TIRES;
                D_800986BE[current_channel] = 45;
                func_80066F84(SOUND_WORN_TIRES, 0.5f, 0x7fff, 0x40, 0);
            }
        }
    } else if ((f64)work_c < (f64)work_b * worn) {
        racers[current_channel].field_52 = 1;
    }
    vehicle->tire_grip[wheel] = work_c;
}

static s32 tires_wear(void) {
    return tire_wear_enabled != 0 && racers[current_channel].status != 1;
}

/* Demand 16 below rate 2000 locks the wheel. */
static void hold_brake(const Vehicle *vehicle, f64 rate_scale) {
    if ((f64)vehicle->brake_demand == 16.0 && rate < 2000.0f) {
        roll_speed = 0.0f;
    } else {
        roll_speed = (f32)((f64)rate / rate_scale);
    }
}

/* Sideways slip is what remains of the wheel velocity beside its rolling
 * direction. */
static void measure_slide(Vehicle *vehicle) {
    vehicle->wheel_rate[wheel] = (s16)(s32)rate;
    slide_x = wheel_x - rolling_x * roll_speed;
    slide_y = wheel_y - rolling_y * roll_speed;
    slide_z = wheel_z - rolling_z * roll_speed;
    slide_speed = func_80075720(length_squared(slide_x, slide_y, slide_z));
}

static void measure_grip(const Vehicle *vehicle) {
    grip = (f32)(vehicle->wheel_load[wheel] + 0x2000) / 1638400.0f;
    grip = grip * ((f32)surface_grip[vehicle->wheel_surface[wheel]] *
                   (vehicle->tire_grip[wheel] + racers[current_channel].field_48));
}

/* The tire holds: remove the whole slip. */
static void hold_slide(const Vehicle *vehicle) {
    wheel_x = wheel_x - slide_x;
    wheel_y = wheel_y - slide_y;
    wheel_z = wheel_z - slide_z;
    select_player(vehicle);
    if (slot < 4) {
        racers[current_channel].slide_surface[wheel] = -1;
        stop_tire_sound(TIRE_SLIDE_ON);
    }
}

/* The tire lets go: remove `grip` of the slip, leaving `work` as the share
 * that remains. */
static void reduce_slide(void) {
    work = grip / slide_speed;
    wheel_x = wheel_x - slide_x * work;
    wheel_y = wheel_y - slide_y * work;
    wheel_z = wheel_z - slide_z * work;
    work = (slide_speed - grip) / slide_speed;
}

static void mark_slide(const Vehicle *vehicle, f64 rumble) {
    if (rumble < (f64)work && rumble_intensity(current_channel - 1) < 32 &&
        racers[current_channel].status != 1) {
        rumble_intensity(current_channel - 1) = 28;
        rumble_ticks(current_channel - 1) = 20;
    }
    racers[current_channel].slide_surface[wheel] = vehicle->wheel_surface[wheel];
    if (player_count < 3) emit_smoke(vehicle);
    start_tire_sound(vehicle, TIRE_SLIDE_START, TIRE_SLIDE_ON);
}

/* rolling_drag is subtracted once the wheel rolls faster than it. */
static void apply_rolling_drag(f32 rolling_drag) {
    grip = rolling_drag;
    if (grip < roll_speed) {
        wheel_x = wheel_x - rolling_x * grip;
        wheel_y = wheel_y - rolling_y * grip;
        wheel_z = wheel_z - rolling_z * grip;
    }
}

/* Lean the yaw velocity of a front wheel toward its rolling direction
 * without changing its length. */
static void self_steer(void) {
    work_b = func_80075720(length_squared(wheel_x, wheel_y, wheel_z));
    if (0.0f < work_b) {
        roll_speed = (f32)((f64)dot(wheel_x, wheel_y, wheel_z, rolling_x, rolling_y, rolling_z) *
                           FRONT_SELF_STEER);
        steered_x = rolling_x * roll_speed + wheel_x;
        steered_y = rolling_y * roll_speed + wheel_y;
        steered_z = rolling_z * roll_speed + wheel_z;
        work = func_80075720(length_squared(steered_x, steered_y, steered_z));
        if (work != 0.0f) {
            work = work_b / work;
            wheel_x = steered_x * work;
            wheel_y = steered_y * work;
            wheel_z = steered_z * work;
        }
    }
}

static void roll_front_wheel(s16 car, Vehicle *vehicle) {
    place_wheel(car, vehicle, 1);
    add_plane_velocity();
    self_steer();
    measure_roll();
    rate = (f32)((f64)roll_speed * FRONT_RATE);
    if (vehicle->brake_latch > 0) {
        /* Unlike the rear, the braked rate itself is never stored. */
        if (rate - vehicle->brake_demand * 10.0f < 0.0f) {
            roll_speed = 0.0f;
            rate = 0.0f;
        }
        hold_brake(vehicle, FRONT_BRAKED_RATE);
    }
    measure_slide(vehicle);
    if (slide_speed != 0.0f) {
        measure_grip(vehicle);
        if (slide_speed <= grip) {
            hold_slide(vehicle);
        } else {
            reduce_slide();
            if (tires_wear()) {
                wear_tire(vehicle, front_slide_wear[race_difficulty] * (work * grip),
                          front_tire_new(vehicle->category, race_difficulty),
                          FRONT_SLIDE_WARNING, FRONT_SLIDE_WORN);
            }
            if (FRONT_SLIDE_MARK < (f64)work && is_player(vehicle)) {
                mark_slide(vehicle, FRONT_SLIDE_RUMBLE);
            } else {
                end_slide(vehicle, FRONT_SLIDE_QUIET);
            }
        }
    } else {
        end_slide(vehicle, FRONT_REST_QUIET);
    }
    apply_rolling_drag(FRONT_ROLLING_DRAG);
    store_wheel_velocity();
}

static void fly_front_wheel(s16 car, Vehicle *vehicle) {
    place_wheel(car, vehicle, 0);
    vehicle->wheel_rate[wheel] -= 40;
    if (vehicle->wheel_rate[wheel] < 0) vehicle->wheel_rate[wheel] = 0;
    add_plane_velocity();
    store_wheel_velocity();
    select_player(vehicle);
    if (slot < 4) {
        racers[current_channel].slide_surface[wheel] = -1;
        stop_airborne_sound();
    }
}

static f32 gearing(const Vehicle *vehicle) {
    return engines[engine_row].final_ratio * engines[engine_row].gear_ratio[vehicle->gear_state];
}

static void lift_throttle(Vehicle *vehicle, s32 step) {
    vehicle->throttle_demand = (s16)(vehicle->throttle_demand - step);
    if (vehicle->throttle_demand < 0) vehicle->throttle_demand = 0;
}

static void stop_spin_sound(const Vehicle *vehicle) {
    select_player(vehicle);
    if (slot < 4) stop_tire_sound(TIRE_SPIN_ON);
}

static void mark_spin(const Vehicle *vehicle) {
    rear_index = (s16)(wheel - FIRST_REAR_WHEEL);
    racers[current_channel].spin_surface[rear_index] = vehicle->wheel_surface[wheel];
    racers[current_channel].spin_amount[rear_index] = spin;
    if (player_count < 3) {
        emit_smoke(vehicle);
        work_c = spin * SPIN_SMOKE_DRIFT;
        smoke_slot(current_channel, slot)->drift_x = (s32)(rolling_x * work_c);
        smoke_slot(current_channel, slot)->drift_y = (s32)(rolling_y * work_c);
        smoke_slot(current_channel, slot)->drift_z = (s32)(rolling_z * work_c);
    }
    start_tire_sound(vehicle, TIRE_SPIN_START, TIRE_SPIN_ON);
}

/* Drive beyond the available traction becomes wheel spin, which lifts the
 * throttle, wears the tire and leaves slightly less than full traction. */
static void spin_wheel(Vehicle *vehicle) {
    spin = drive - grip;
    if (10.0f < spin && vehicle->steering_demand < 3 && vehicle->steering_demand >= -2) {
        lift_throttle(vehicle, 20);
    }
    if (15.0f < spin) lift_throttle(vehicle, 9);
    if (10.0f < spin) spin = 10.0f;
    if (tires_wear()) {
        wear_tire(vehicle, rear_spin_wear[race_difficulty] * spin,
                  rear_tire_new(vehicle->category, race_difficulty), SPIN_WARNING, SPIN_WORN);
    }
    drive = (f32)((f64)grip - (f64)spin * SPIN_DRIVE_LOSS);
    if ((f64)drive < SPIN_DRIVE_LIMIT) drive = SPIN_DRIVE_FLOOR;
    if (SPIN_MARK < (f64)spin && is_player(vehicle)) {
        mark_spin(vehicle);
    } else {
        racers[current_channel].spin_surface[wheel - FIRST_REAR_WHEEL] = -1;
        if ((f64)spin < SPIN_QUIET) stop_spin_sound(vehicle);
    }
}

/* Engine force on a grounded rear wheel. A coasting car is slowed by the
 * engine through the selected gear instead. */
static void drive_wheel(Vehicle *vehicle) {
    engine_row = (s16)vehicle->category;
    grip = (f32)((f64)(racers[current_channel].field_48 + vehicle->tire_grip[wheel]) * TRACTION_THIRD *
                 ((f64)(f32)surface_grip[vehicle->wheel_surface[wheel]] * TRACTION_PERCENT));
    measure_roll();
    work = roll_speed;
    if (work != 0.0f && vehicle->gear_state == 0) vehicle->gear_state += 1;
    if (work <= 0.0f) work = 1.0f;
    if (vehicle->gear_state != 0 && vehicle->field_ae == 0) {
        drive = (f32)(vehicle->field_9c * vehicle->engine_speed) / (work * DRIVE_DIVISOR);
    } else {
        drive = 0.0f;
    }
    if (drive != 0.0f) {
        if (grip < drive) {
            spin_wheel(vehicle);
        } else {
            if (is_player(vehicle)) {
                racers[current_channel].spin_surface[wheel - FIRST_REAR_WHEEL] = -1;
            }
            spin = 0.0f;
            stop_spin_sound(vehicle);
        }
        return;
    }
    select_player(vehicle);
    if (slot < 4) {
        racers[current_channel].spin_surface[wheel - FIRST_REAR_WHEEL] = -1;
        stop_tire_sound(TIRE_SPIN_ON);
    }
    spin = 0.0f;
    if (roll_speed != 0.0f) {
        work = gearing(vehicle);
        drive = (-roll_speed * work) / (f32)(vehicle->gear_state * 100);
    } else {
        drive = 0.0f;
    }
}

/* Accelerate the wheel; a spinning wheel also pushes along a direction
 * turned by 1.75 times the steering angle. */
static void apply_drive(const Vehicle *vehicle) {
    wheel_x = wheel_x + drive * rolling_x;
    wheel_y = wheel_y + drive * rolling_y;
    wheel_z = wheel_z + drive * rolling_z;
    if (spin != 0.0f) {
        work_c = (f32)((f64)vehicle->steering_demand * 1.75 * SPIN_RADIANS);
        work_sin = func_80075730(work_c);
        work_cos = func_800758F0(work_c);
        wheel_z = (f32)((f64)wheel_z + (f64)spin * 0.5 * (f64)(rolling_z * work_cos - rolling_x * work_sin));
        wheel_x = (f32)((f64)wheel_x + (f64)spin * 0.5 * (f64)(rolling_x * work_cos + rolling_z * work_sin));
    }
}

/* Keep the wheel within the upper engine speed of the selected gear. */
static void limit_engine(const Vehicle *vehicle) {
    rate = (f32)((f64)roll_speed * REAR_RATE + (f64)(spin * 90.0f));
    engine_row = (s16)vehicle->category;
    work = racers[current_channel].field_4c * engines[engine_row].final_ratio *
           engines[engine_row].gear_ratio[vehicle->gear_state];
    gear_speed = (s16)(s32)(rate * work);
    gear_limit = engines[engine_row].upper_speed;
    scratch_half = (s16)(gear_speed - gear_limit);
    if (scratch_half > 0) {
        if (scratch_half >= 3001) {
            rate = (f32)(gear_limit + 2000) / work;
        } else if ((f32)gear_speed - spin * 90.0f * work < (f32)gear_limit) {
            rate = (f32)gear_limit / work;
        } else {
            rate = (f32)(((f64)gear_speed - (f64)gear_limit * LIMITER_DROP) / (f64)work);
        }
        roll_speed = (f32)((f64)rate / LIMITED_RATE);
    }
}

static void roll_rear_wheel(s16 car, Vehicle *vehicle) {
    place_wheel(car, vehicle, 1);
    add_plane_velocity();
    drive_wheel(vehicle);
    apply_drive(vehicle);
    measure_roll();
    if (roll_speed < 0.0f) roll_speed = 0.0f;
    limit_engine(vehicle);
    if (vehicle->brake_latch < 0) {
        roll_speed = (f32)((f64)roll_speed - (f64)roll_speed * LATCH_DRAG);
    }
    if (vehicle->brake_latch > 0) {
        rate = rate - vehicle->brake_demand * 10.0f;
        if (rate < 0.0f) {
            roll_speed = 0.0f;
            rate = 0.0f;
        }
        hold_brake(vehicle, REAR_BRAKED_RATE);
    }
    measure_slide(vehicle);
    if (slide_speed != 0.0f) {
        measure_grip(vehicle);
        work = (f32)((f64)(vehicle->tire_grip[3] + vehicle->tire_grip[2]) * 0.5);
        work = (f32)(SPIN_GRIP_BASE - (1.0 - (f64)work) * 4.0);
        grip = grip - spin * work;
        if ((f64)grip < 1.0) grip = 1.0f;
        if (slide_speed <= grip) {
            hold_slide(vehicle);
        } else {
            reduce_slide();
            if (tires_wear()) {
                wear_tire(vehicle, rear_slide_wear[race_difficulty] * (work * grip),
                          rear_tire_new(vehicle->category, race_difficulty),
                          REAR_SLIDE_WARNING, REAR_SLIDE_WORN);
            }
            if (REAR_SLIDE_MARK < (f64)work && is_player(vehicle)) {
                mark_slide(vehicle, REAR_SLIDE_RUMBLE);
            } else {
                end_slide(vehicle, REAR_SLIDE_QUIET);
            }
        }
    } else {
        end_slide(vehicle, REAR_REST_QUIET);
    }
    apply_rolling_drag(REAR_ROLLING_DRAG);
    store_wheel_velocity();
}

/* An airborne driven wheel revs freely up to 500 above the upper speed. */
static void fly_rear_wheel(s16 car, Vehicle *vehicle) {
    place_wheel(car, vehicle, 0);
    rate = (f32)((f64)vehicle->field_94 * AIR_THROTTLE_RATE + (f64)vehicle->wheel_rate[wheel]);
    engine_row = (s16)vehicle->category;
    work = gearing(vehicle);
    gear_speed = (s16)(s32)(rate * work);
    gear_limit = (s16)(engines[engine_row].upper_speed + 500);
    if (gear_limit < gear_speed) rate = (f32)gear_limit / work;
    vehicle->wheel_rate[wheel] = (s16)(s32)rate;
    add_plane_velocity();
    store_wheel_velocity();
    select_player(vehicle);
    if (slot < 4) {
        racers[current_channel].slide_surface[wheel] = -1;
        racers[current_channel].spin_surface[wheel - FIRST_REAR_WHEEL] = -1;
        stop_airborne_sound();
    }
}

static void update_front_wheels(s16 car, Vehicle *vehicle) {
    face_forward(car);
    work_c = (f32)((f64)vehicle->steering_demand * FRONT_RADIANS);
    work_sin = func_80075730(work_c);
    work_cos = func_800758F0(work_c);
    rolling_x = local_x * work_cos - local_z * work_sin;
    rolling_y = local_y;
    rolling_z = local_z * work_cos + local_x * work_sin;
    wheel = 0;
    contact_bit = 0x10;
    do {
        if (vehicle->contact_flags & contact_bit) roll_front_wheel(car, vehicle);
        else fly_front_wheel(car, vehicle);
        ++wheel;
        contact_bit *= 2;
    } while (wheel != FIRST_REAR_WHEEL);
}

static void update_rear_wheels(s16 car, Vehicle *vehicle) {
    face_forward(car);
    rolling_x = local_x;
    rolling_y = local_y;
    rolling_z = local_z;
    wheel = FIRST_REAR_WHEEL;
    contact_bit = 0x40;
    do {
        if (vehicle->contact_flags & contact_bit) roll_rear_wheel(car, vehicle);
        else fly_rear_wheel(car, vehicle);
        ++wheel;
        contact_bit *= 2;
    } while (wheel != WHEELS);
}

/* The mean tangential wheel speed becomes the yaw step, exaggerated while
 * the car drifts against the turn. The facing pair turns by that step. */
static void integrate_yaw(Vehicle *vehicle) {
    work_sin = (f32)((f64)(wheels[1].side_speed +
                           (wheels[2].side_speed + wheels[3].side_speed + wheels[0].side_speed)) * -0.25);
    work_sin = work_sin / func_80075720(work_sin * work_sin + YAW_ARM_SQUARED);
    tangent_x = rolling_z * normal_y - rolling_y * normal_z;
    tangent_y = rolling_x * normal_z - rolling_z * normal_x;
    tangent_z = rolling_y * normal_x - rolling_x * normal_y;
    work_b = func_80075720(length_squared(plane_x, plane_y, plane_z));
    if (60.0f < work_b) {
        work = dot(plane_x, plane_y, plane_z, tangent_x, tangent_y, tangent_z) / work_b;
        if ((f64)work_sin < YAW_NEGATIVE && DRIFT_POSITIVE <= (f64)work) {
            work_sin = (f32)((f64)work_sin * (1.0 + (f64)work_sin * 3.5));
        }
        if (YAW_POSITIVE < (f64)work_sin && (f64)work < DRIFT_NEGATIVE) {
            work_sin = (f32)((f64)work_sin * (1.0 - (f64)work_sin * 3.5));
        }
    }
    if (YAW_DEAD_POSITIVE < (f64)work_sin || (f64)work_sin <= YAW_DEAD_NEGATIVE) {
        work_cos = func_80075720(1.0f - work_sin * work_sin);
    } else {
        work_sin = 0.0f;
        work_cos = 1.0f;
    }
    vehicle->yaw_sin = work_sin;
    vehicle->yaw_cos = work_cos;
    old_facing_x = vehicle->field_40;
    old_facing_z = vehicle->field_44;
    tangent_z = old_facing_z * work_cos + old_facing_x * work_sin;
    vehicle->field_44 = tangent_z;
    tangent_x = old_facing_x * work_cos - old_facing_z * work_sin;
    vehicle->field_40 = tangent_x;
}

/* The mean wheel velocity becomes the car's. Vertical velocity is computed
 * but not written back to the vehicle. */
static void integrate_velocity(Vehicle *vehicle) {
    wheel_z = 0.0f;
    wheel_y = 0.0f;
    wheel_x = 0.0f;
    wheel = 0;
    do {
        work = wheels[wheel].radial_speed;
        wheel_x = wheel_x + wheels[wheel].radial_x * work;
        wheel_y = wheel_y + wheels[wheel].radial_y * work;
        wheel_z = wheel_z + wheels[wheel].radial_z * work;
        work = wheels[wheel].side_speed;
        wheel_x = wheel_x + wheels[wheel].side_x * work;
        wheel_y = wheel_y + wheels[wheel].side_y * work;
        wheel_z = wheel_z + wheels[wheel].side_z * work;
        ++wheel;
    } while (wheel != WHEELS);
    plane_x = (f32)((f64)wheel_x * 0.25);
    plane_y = (f32)((f64)wheel_y * 0.25);
    plane_z = (f32)((f64)wheel_z * 0.25);
    work = func_80075720(length_squared(plane_x, plane_y, plane_z));
    vehicle->speed = (s32)((f64)work * SPEED_SCALE);
    plane_x = plane_x + lift_x;
    plane_y = plane_y + lift_y;
    plane_z = plane_z + lift_z;
    tangent_x = (f32)((f64)(start_x - plane_x) * CHANGE_X);
    tangent_y = (f32)((f64)(start_y - plane_y) * CHANGE_Y);
    tangent_z = (f32)((f64)(start_z - plane_z) * CHANGE_Z);
    vehicle->field_78 = tangent_x;
    vehicle->field_7c = tangent_y;
    vehicle->field_80 = tangent_z;
    vehicle->velocity_x = plane_x;
    vehicle->velocity_z = plane_z;
    vehicle->field_98 = (f32)((vehicle->wheel_rate[3] + vehicle->wheel_rate[2]) >> 1);
}

__attribute__((section(".recomp_patch")))
void func_8001EC1C(s16 car) {
    Vehicle *vehicle = &vehicles[car];
    distribute_load(vehicle);
    update_suspension(vehicle);
    split_velocity(vehicle);
    update_front_wheels(car, vehicle);
    update_rear_wheels(car, vehicle);
    integrate_yaw(vehicle);
    integrate_velocity(vehicle);
    if (is_player(vehicle)) func_80025834(car);
}
