#include "vehicle_update.h"
#include "native_ticks.h"

/* Host input queries and read-only observers leave all game state here.
 * The game thread owns all demand,
 * accumulator and latch updates. Bit 30 requests a read-only diagnostic. */
#define INPUT_ANALOG 0x80000000u
#define INPUT_PROBE  0x40000000u

static s32 input_port(void) {
    return now_channel >= 1 && now_channel <= 4 && now_vehicle >= 0
        ? now_channel - 1 : -1;
}

static void apply_throttle(s16 previous, s32 captured) {
    s32 port = input_port();
    if (port < 0) return;
    u32 sample = lambo_vehicle_input(port, 0);
    if ((sample & (INPUT_ANALOG | INPUT_PROBE)) == 0) return;
    if (sample & INPUT_ANALOG) {
        Vehicle* vehicle = &vehicles[now_vehicle];
        s32 pressed = selected_pad == &controller_pads[port] &&
            (selected_pad->buttons & BUTTONS_THROTTLE) != 0;
        if (!pressed) {
            s16 limit = racers[now_channel].pace_whole;
            s32 target = limit <= 0 ? 0 :
                (((sample & 0xffffu) * (u32)limit + 32767u) / 65535u);
            s32 demand = captured ? previous : vehicle->throttle_demand;
            if (demand < target) {
                demand += tick_share(10);
                if (demand > target) demand = target;
            } else if (demand > target) {
                demand -= tick_share(10);
                if (demand < target) demand = target;
            }
            vehicle->throttle_demand = (s16)demand;
        }
    }
    if ((sample & INPUT_PROBE) && is_first_tick()) lambo_vehicle_observe(0, 0, sample);
}

/* The lamp of the brake gets brighter and darker once an update. */
static void hold_brake(void) {
    if (is_first_tick() || !(vehicles[now_vehicle].brake_latch & BRAKE_LATCH_COUNT)) show_pressed_brake_part();
}

static void release_brake(void) {
    if (is_first_tick()) show_released_brake_part();
    else vehicles[now_vehicle].brake_demand = 0.0f;
}

/* No brake button is down, so the pedal brakes, or nothing does. It asks for the
 * brakes as the button does: the lamp, the latch and the force stay in step, and the
 * force carries on from the button's. Pedal force rises by one unit an update. */
static void brake_with_pedal(u32 sample) {
    Vehicle* vehicle = &vehicles[now_vehicle];
    f32 target = sample & INPUT_ANALOG ? ((f32)(sample & 0xffffu) / 65535.0f) * 16.0f : 0.0f;
    if (!(target > 0.0f)) {
        release_brake();
        return;
    }
    f32 demand = vehicle->brake_latch & BRAKE_LATCH_COUNT ? vehicle->brake_demand + tick_share_f32(1.0f) : 1.0f;
    hold_brake();
    vehicle->brake_demand = demand < target ? demand : target;
}

static s32 player_one_steering(void) {
    return now_channel == 1 && selected_pad == &controller_pads[0] &&
        control_scheme(0) != SCHEME_WHEEL && now_vehicle >= 0;
}

static s32 steering_shape_query(s8 raw, s32 direct, s32 advance) {
    return (s32)lambo_vehicle_input(((u32)tick_number << 20) | ((u32)tick_shift << 18) |
        (((u32)(advance != 0)) << 17) |
        (((u32)(direct != 0)) << 16) | (((u32)(raw & 0xff)) << 8), 3);
}

/* In a mirrored race the road that bends to the right on the screen bends to the left. */
static s8 stick_across(s8 raw) {
    if (!lambo_is_mirrored()) return raw;
    return raw == -128 ? 127 : (s8)-raw;
}

static s16 steering_raw(s8 raw) {
    u32 settings = lambo_vehicle_input(0, 2);
    s32 deadzone = settings & 255u;
    s32 shaped = raw;
    s32 magnitude;
    if (!player_one_steering()) return raw;
    if ((settings & 512u) != 0) shaped = steering_shape_query(raw, settings & 256u, 1);
    if (deadzone == 4 && shaped == raw) return raw;
    magnitude = shaped < 0 ? -shaped : shaped;
    if (shaped == 0 || magnitude < deadzone) return 0;
    magnitude = magnitude - deadzone + 4;
    return (s16)(shaped < 0 ? -magnitude : magnitude);
}

/* Returns nonzero when the stick alone gives the angle. */
static s32 steering_direct(void) {
    u32 settings = lambo_vehicle_input(0, 2);
    if (!player_one_steering()) return 0;
    s16 authored = steering_work;
    if (settings & 256u) {
        s32 raw = stick_across(controller_pads[0].stick_x);
        s32 magnitude;
        s32 index;
        s32 curve;
        if ((settings & 512u) != 0) raw = steering_shape_query((s8)raw, 1, 0);
        magnitude = raw < 0 ? -raw : raw;
        index = magnitude - (s32)(settings & 255u);
        if (index > STEERING_CURVE_LAST) index = STEERING_CURVE_LAST;
        curve = raw == 0 || index < 0 ? 0 : (race_difficulty != 0 ?
            expert_steering_curve[index] : novice_steering_curve[index]);
        steering_work = (s16)(raw < 0 ? -curve : curve);
        vehicles[now_vehicle].steering_accumulator = steering_work;
    }
    if (is_first_tick()) lambo_vehicle_observe(2, authored, settings);
    return (settings & 256u) != 0;
}

/* Recovered USA linked-object update. Calls retain their original ordering.
 * Arithmetic casts preserve the original halfword stores and float rounding.
 * Working values stay in the shared scratch, as in the original. */
#define this_car (&vehicles[now_vehicle])
#define this_racer (&racers[now_channel])
#define NOTICE_UPDATES 600
#define END_UPDATES 150                 /* from the end of the race to the fade */
#define THROTTLE_STEP 10
#define FULL_THROTTLE 100
#define FULL_BRAKE 16.0f
#define PEDAL_REST 7                    /* the first stick units of a wheel's pedals do nothing */
#define PEDAL_TRAVEL 64

static void take_buttons(s16 port, s16 mask) {
    consumed_buttons(port) |= mask;
    pressed_buttons(port) &= ~mask;
}

static void turn_finish_camera(void) {
    if (camera_heading[now_channel] != 180) {
        camera_heading[now_channel] += tick_share(4);
        if (camera_heading[now_channel] > 180) camera_heading[now_channel] = 180;
    }
    if ((s32)camera_distance[now_channel] < 100) camera_distance[now_channel] = 500;
    if ((s32)camera_distance[now_channel] < finish_camera_distance[player_count]) camera_distance[now_channel] += tick_share(25);
    if (finish_camera_distance[player_count] < (s32)camera_distance[now_channel]) camera_distance[now_channel] -= tick_share(25);
}

/* The camera settles behind the car's back and shows the final notice, while
 * the computer drives on. */
static void update_finished_player(void) {
    turn_finish_camera();
    notice[now_channel] = this_racer->place != 1 ? NOTICE_FINISH : NOTICE_WINNER;
    notice_ticks[now_channel] = NOTICE_UPDATES;
    drive_computer_car();
    update_waypoint_progress();
    update_engine();
}

/* Three and four players have every second view only. */
static void choose_view(s16 port, s16 next_button, s16 previous_button) {
    if ((pressed_buttons(port) & next_button) && camera_view[now_channel] < 3) {
        take_buttons(port, next_button);
        camera_view[now_channel] += 1;
        if (player_count >= 3 && (camera_view[now_channel] & 1)) camera_view[now_channel] = 2;
    }
    if ((pressed_buttons(port) & previous_button) && camera_view[now_channel] != 0) {
        take_buttons(port, previous_button);
        camera_view[now_channel] -= 1;
        if (player_count >= 3 && (camera_view[now_channel] & 1)) camera_view[now_channel] = 0;
    }
}

static void show_final_notice(s16 number) {
    notice[now_channel] = number;
    notice_ticks[now_channel] = NOTICE_UPDATES;
}

static s32 a_player_finished(void) {
    return racers[1].status == RACER_FINISHED || racers[2].status == RACER_FINISHED;
}

static void end_without_finish(void) {
    if (race_phase == PHASE_TIME_OUT) return;
    race_phase = PHASE_TIME_OUT;
    phase_timer = END_UPDATES;
}

/* The arcade clock is at zero: the car rolls out. With two players the race goes
 * on to the results if the other one finished. */
static void run_out_of_time(void) {
    this_car->throttle_demand = 0;
    if (this_car->speed < 10) {
        this_car->speed = 0;
        if (player_count != 2) {
            end_without_finish();
            show_final_notice(NOTICE_GAME_OVER);
        } else if (a_player_finished()) {
            if (this_racer->status == RACER_FINISHED) return;
            show_final_notice(NOTICE_RETIRE);
            if (race_phase == PHASE_FINISHED) return;
            race_phase = PHASE_FINISHED;
            phase_timer = END_UPDATES;
            this_racer->place = this_racer->rank;
            RaceTime *const result = round_time(now_channel - 1, race_round);
            result->part[TICKS] = -1;
            result->part[SECONDS] = -1;
            result->part[MINUTES] = -1;
        } else if (vehicles[vehicle_of_channel[1]].speed == 0 && vehicles[vehicle_of_channel[2]].speed == 0) {
            end_without_finish();
            show_final_notice(NOTICE_GAME_OVER);
        }
    } else if (player_count == 2 && a_player_finished() && this_racer->status != RACER_FINISHED) {
        show_final_notice(NOTICE_RETIRE);
        this_racer->status = RACER_TIMED_OUT;
    }
}

/* A wheel's accelerator is the upper half of the stick. */
static void throttle_from_wheel(void) {
    if (race_phase < PHASE_RACING) {
        this_car->throttle_demand = 0;
        return;
    }
    scratch = (s16)selected_pad->stick_y;
    if (scratch <= 0) {
        this_car->throttle_demand = 0;
        return;
    }
    scratch -= PEDAL_REST;
    if (scratch < 0) scratch = 0;
    else if (scratch > PEDAL_TRAVEL) scratch = PEDAL_TRAVEL;
    scratch = (s16)(s32)((f64)(f32)scratch * 1.5625);       /* to percent */
    scratch -= this_car->throttle_demand;
    if (scratch > tick_share(THROTTLE_STEP)) scratch = tick_share(THROTTLE_STEP);
    else if (scratch < -tick_share(THROTTLE_STEP)) scratch = -tick_share(THROTTLE_STEP);
    this_car->throttle_demand += scratch;
}

static void throttle_from_buttons(void) {
    if (selected_pad->buttons & BUTTONS_THROTTLE) {
        this_car->throttle_demand += tick_share(THROTTLE_STEP);
        if (this_racer->pace_whole < this_car->throttle_demand) this_car->throttle_demand = this_racer->pace_whole;
    } else {
        this_car->throttle_demand -= tick_share(THROTTLE_STEP);
        if (this_car->throttle_demand < 0) this_car->throttle_demand = 0;
    }
}

static void shift_up(void) {
    if (engines[this_car->category].top_gear != this_car->gear) this_car->gear += 1;
}

static void shift_down(void) {
    if (this_car->gear >= 2) this_car->gear -= 1;
}

static void shift_gears(s16 port) {
    if (control_scheme(port) == SCHEME_WHEEL) {
        scratch = pressed_buttons(port) & (PAD_UP | BUTTON_R);
        if (scratch != 0) {
            take_buttons(port, scratch);
            shift_up();
        }
        scratch = pressed_buttons(port) & (PAD_DOWN | BUTTON_L);
        if (scratch != 0) {
            take_buttons(port, scratch);
            shift_down();
        }
        return;
    }
    if (pressed_buttons(port) & BUTTON_R) {
        take_buttons(port, BUTTON_R);
        shift_up();
    }
    if (pressed_buttons(port) & BUTTON_C_DOWN) {
        take_buttons(port, BUTTON_C_DOWN);
        shift_down();
    }
}

static void pull_hand_brake(s16 port) {
    const s32 button = control_scheme(port) == SCHEME_WHEEL ? BUTTON_Z : BUTTON_C_RIGHT;
    if (selected_pad->buttons & button) this_car->brake_latch |= HAND_BRAKE;
    else this_car->brake_latch &= BRAKE_LATCH_COUNT;
}

/* A wheel's brake pedal is the lower half of the stick; the button of a
 * controller brakes harder with every update. */
static void brake(s16 port, u32 sample) {
    if (control_scheme(port) == SCHEME_WHEEL) {
        if (selected_pad->stick_y < -PEDAL_REST) {
            hold_brake();
            scratch = -PEDAL_REST - selected_pad->stick_y;
            if (scratch > PEDAL_TRAVEL) scratch = PEDAL_TRAVEL;
            work = (f32)((f64)(f32)scratch * 0.015625);     /* to a share */
            this_car->brake_demand = (f32)(s16)(s32)((f64)work * 16.0);
        } else if (this_racer->status == RACER_TIMED_OUT) {
            hold_brake();
            this_car->brake_demand = FULL_BRAKE;
        } else {
            brake_with_pedal(sample);
        }
    } else if ((selected_pad->buttons & BUTTON_B) || this_racer->status == RACER_TIMED_OUT) {
        if (!(this_car->brake_latch & BRAKE_LATCH_COUNT)) this_car->brake_demand = 1.0f;
        hold_brake();
        this_car->brake_demand = (f32)((f64)this_car->brake_demand + tick_share_f64(1.0));
        if ((f64)this_car->brake_demand > 16.0) this_car->brake_demand = FULL_BRAKE;
    } else {
        brake_with_pedal(sample);
    }
}

/* Throttle and brake together free the engine from the wheels, and so does the
 * countdown. */
static void press_clutch(s16 port) {
    if (control_scheme(port) != SCHEME_CONTROLLER) return;
    const u16 buttons = selected_pad->buttons;
    this_car->clutch = (buttons & BUTTONS_THROTTLE) && (buttons & BUTTON_B);
    if (race_phase < PHASE_RACING) this_car->clutch = 1;
}

/* Fully analog: a curve gives the degrees for each stick position. */
#define STICK_REST 4
static s16 steering_from_curve(s16 stick) {
    stick -= STICK_REST;
    if (stick < 0) return 0;
    if (stick > STEERING_CURVE_LAST) stick = STEERING_CURVE_LAST;
    return race_difficulty != 0 ? expert_steering_curve[stick] : novice_steering_curve[stick];
}

/* Semi-analog: a stick at the edge steers further with every update, and less
 * again when it comes back. The two sides differ: only on the negative one does
 * a change of sides use the start value at once. */
#define STICK_EDGE 60
static void semi_analog_positive(s16 port) {
    steering_work -= STICK_REST;
    if (steering_work < 0) {
        steering_work = 0;
    } else if (steering_work >= STICK_EDGE) {
        if (semi_steering[port] < 0) {
            semi_steering[port] = semi_start[race_difficulty];
        } else if (semi_steering[port] >= this_car->steering_accumulator) {
            semi_steering[port] += tick_share(semi_step[race_difficulty]);
            if (semi_most[race_difficulty] < semi_steering[port]) semi_steering[port] = semi_most[race_difficulty];
            steering_work = semi_steering[port];
        } else {
            steering_work = semi_start[race_difficulty];
        }
    } else if (semi_steering[port] < 0) {
        steering_work = 0;
        semi_steering[port] = 0;
    } else if (semi_start[race_difficulty] < semi_steering[port]) {
        semi_steering[port] -= tick_share((s16)(semi_step[race_difficulty] * 2));
        steering_work = semi_steering[port];
    } else {
        steering_work = (s16)(s32)(semi_share[race_difficulty] * (f32)steering_work);
        semi_steering[port] = steering_work;
    }
}

static void semi_analog_negative(s16 port) {
    steering_work += STICK_REST;
    if (steering_work > 0) {
        steering_work = 0;
    } else if (steering_work <= -STICK_EDGE) {
        if (semi_steering[port] > 0) {
            semi_steering[port] = -semi_start[race_difficulty];
            steering_work = semi_steering[port];
        } else if (this_car->steering_accumulator >= semi_steering[port]) {
            semi_steering[port] -= tick_share(semi_step[race_difficulty]);
            if (semi_steering[port] < -semi_most[race_difficulty]) semi_steering[port] = -semi_most[race_difficulty];
            steering_work = semi_steering[port];
        } else {
            steering_work = -semi_start[race_difficulty];
        }
    } else if (semi_steering[port] > 0) {
        steering_work = 0;
        semi_steering[port] = 0;
    } else if (semi_steering[port] < -semi_start[race_difficulty]) {
        semi_steering[port] += tick_share((s16)(semi_step[race_difficulty] * 2));
        steering_work = semi_steering[port];
    } else {
        steering_work = (s16)(s32)(semi_share[race_difficulty] * (f32)steering_work);
        semi_steering[port] = steering_work;
    }
}

static s16 steer_with_stick(s16 port) {
    s16 target;
    if (pit_stops_enabled != 0) {
        third_index = this_car->category;
        work = (f32)((f64)(this_car->tire_grip[1] + this_car->tire_grip[0]) * 0.5);
        work = (f32)(1.0 - ((1.0 - (f64)(front_tire_new(third_index, race_difficulty) / work)) * FULL_PART_OF_WEAR));
    } else {
        work = 1.0f;
    }
    if (semi_analog(port) == 0) {
        if (steering_work >= 0) steering_work = steering_from_curve(steering_work);
        else steering_work = -steering_from_curve(-steering_work);
    } else if (steering_work >= 0) {
        semi_analog_positive(port);
    } else {
        semi_analog_negative(port);
    }
    steering_work = (s16)(s32)((f32)steering_work * work);
    target = steering_work;
    /* No faster than the steering can follow. */
    scratch = steering_work - this_car->steering_accumulator;
    if (tick_share(steering_rate[race_difficulty]) < scratch)
        steering_work = tick_share(steering_rate[race_difficulty]) + this_car->steering_accumulator;
    if (scratch < -tick_share(steering_rate[race_difficulty]))
        steering_work = this_car->steering_accumulator - tick_share(steering_rate[race_difficulty]);
    this_car->steering_accumulator = steering_work;
    return target;
}

#define WHEEL_REST 7
#define WHEEL_LIMIT 60
static void steer_with_wheel(void) {
    if (steering_work >= 0) {
        steering_work -= WHEEL_REST;
        if (steering_work < 0) steering_work = 0;
        if (steering_work > WHEEL_LIMIT) steering_work = WHEEL_LIMIT;
    } else {
        steering_work += WHEEL_REST;
        if (steering_work > 0) steering_work = 0;
        if (steering_work < -WHEEL_LIMIT) steering_work = -WHEEL_LIMIT;
    }
    steering_work = (s16)(steering_work >> 1);
}

/* Less steering at speed, by the part of the speed along the front wheels. */
static f32 steering_share(void) {
    local_x = this_car->facing_x;
    local_z = this_car->facing_z;
    angle = (f32)((f64)this_car->steering_demand * DEGREES_TO_RADIANS);
    sine = sine_of(angle);
    cosine = cosine_of(angle);
    tangent_x = (local_x * cosine) + (local_z * sine);
    tangent_z = (local_z * cosine) - (local_x * sine);
    delta_x = this_car->velocity_x;
    delta_z = this_car->velocity_z;
    work = (delta_x * tangent_x) + (delta_z * tangent_z);
    if (work < 0.0f) work = -work;
    scratch = (s16)(s32)((f64)work * SPEED_STEP);
    return steering_share_by_speed[scratch];
}

static void soften_steering(void) {
    if (this_car->speed <= 60) return;
    steering_work = (s16)(s32)(steering_share() * (f32)steering_work);
}

#ifndef LAMBO_GUEST_VANILLA
/* A tick's part of the steering is often less than a whole degree, and the original's
 * whole degrees would lose it. So the wheels of a ticking car turn by parts of a degree,
 * as fast as the original's, to the whole degree that the original would hold. */
static void turn_by_parts(s16 stick_angle, s32 at_once) {
    TickingCar *const car = &ticking[now_vehicle];
    f32 at = car->wheel_angle;
    f32 target = (f32)steering_work;
    if (at - (f32)this_car->steering_demand >= 1.0f || (f32)this_car->steering_demand - at >= 1.0f)
        at = (f32)this_car->steering_demand;        /* something else has turned the wheels */
    if (!at_once) {
        const f32 share = this_car->speed > 60 ? steering_share() : 1.0f;
        const f32 step = tick_share_f32((f32)steering_rate[race_difficulty]) * share;
        target = (f32)(s32)(share * (f32)stick_angle);
        if (at + step < target) target = at + step;
        else if (target < at - step) target = at - step;
    }
    car->wheel_turn = target - at;
    car->wheel_angle = target;
    steering_work = (s16)(s32)target;
}
#endif

static void press_throttle(s16 port) {
    s16 throttle_before = 0;
    s32 throttle_captured = 0;
    if (race_mode == MODE_ARCADE && arcade_time == 0) {
        if (is_first_tick()) run_out_of_time();
    } else if (control_scheme(port) == SCHEME_WHEEL) {
        throttle_from_wheel();
    } else {
        throttle_before = this_car->throttle_demand;
        throttle_captured = (lambo_vehicle_input(port, 0) & (INPUT_ANALOG | INPUT_PROBE)) != 0;
        throttle_from_buttons();
    }
    apply_throttle(throttle_before, throttle_captured);
}

static void press_brake(s16 port) {
    pull_hand_brake(port);
    const u32 brake_sample = lambo_vehicle_input(port, 1);
    brake(port, brake_sample);
    if ((brake_sample & INPUT_PROBE) && is_first_tick()) lambo_vehicle_observe(1, 0, brake_sample);
}

static void turn_steering_wheel(s16 port) {
    steering_work = steering_raw(stick_across(selected_pad->stick_x));
    s16 stick_angle = 0;
    s32 at_once = 0;
    if (control_scheme(port) != SCHEME_WHEEL) {
        stick_angle = steer_with_stick(port);
    } else {
        steer_with_wheel();
        at_once = 1;
    }
    soften_steering();
    at_once |= steering_direct();
#ifndef LAMBO_GUEST_VANILLA
    if (tick_shift != 0) turn_by_parts(stick_angle, at_once);
#else
    (void)stick_angle;
    (void)at_once;
#endif
    this_car->steering_demand = steering_work;
}

static void drive_player_car(s16 port) {
    if (control_scheme(port) == SCHEME_WHEEL) choose_view(port, BUTTON_C_DOWN, BUTTON_C_UP);
    else choose_view(port, PAD_DOWN, PAD_UP);
    camera_heading[now_channel] = 0;
    press_throttle(port);
    if (this_car->manual_gearbox != 0) shift_gears(port);
    press_brake(port);
    press_clutch(port);
    turn_steering_wheel(port);
    update_waypoint_progress();
    steer_every_tick();
    update_engine();
    /* Read-only feedback after the human physics update. */
    if (is_last_tick()) lambo_vehicle_observe(3, 0, 0);
}

/* The player's pit box, in third_index, and the way a car stands in it. On a
 * reversed circuit it is the other box, turned around. */
static f32 player_box_heading(f64 half_turn) {
    if (race_reversed == 0) {
        third_index = now_channel;
        return pit_place(race_circuit, third_index)->heading;
    }
    third_index = 2 - now_channel;
    return (f32)((f64)pit_place(race_circuit, third_index)->heading + half_turn);
}

/* Drives on to the middle of the box. Returns 1 when the car has reached it. */
static s32 reach_box(void) {
    delta_x = pit_place(race_circuit, third_index)->x - this_car->position_x;
    delta_z = pit_place(race_circuit, third_index)->z - this_car->position_z;
    tangent_x = this_car->velocity_x;
    tangent_z = this_car->velocity_z;
    reach = (delta_x * sine) + (delta_z * cosine);
    return reach <= square_root((tangent_x * tangent_x) + (tangent_z * tangent_z));
}

static void stop_in_box(void) {
    this_car->position_x = pit_place(race_circuit, third_index)->x;
    this_car->position_z = pit_place(race_circuit, third_index)->z;
    this_car->velocity_z = 0.0f;
    this_car->velocity_x = 0.0f;
}

#define PIT_LANE_LENGTH 1000.0f
#define PIT_LANE_SPEED 10
static void brake_in_pit_lane(void) {
    show_pressed_brake_part();
    this_car->brake_demand = 15.0f;
}

static void creep_in_pit_lane(void) {
    this_car->throttle_demand += THROTTLE_STEP;
    if (this_car->throttle_demand > FULL_THROTTLE) this_car->throttle_demand = FULL_THROTTLE;
}

static void stand_level(void) {
    show_released_brake_part();
    this_car->ground_normal_y = 1.0f;
    this_car->ground_normal_z = 0.0f;
    this_car->ground_normal_neg_x = 0.0f;
    pose_car_on_ground(now_vehicle);
}

static s32 out_of_pit_lane(void) {
    delta_x = this_car->position_x - pit_place(race_circuit, third_index)->x;
    delta_z = this_car->position_z - pit_place(race_circuit, third_index)->z;
    reach = square_root((delta_x * delta_x) + (delta_z * delta_z));
    return reach > PIT_LANE_LENGTH;
}

static void drive_out_of_box(void) {
    this_car->gear = 1;
    this_car->throttle_demand = FULL_THROTTLE;
    drive_computer_car();
    update_engine();
}

static void player_drives_in(void) {
    pit_restart[now_channel - 1] = 1;           /* the crew starts over */
    this_car->yaw_sin = 0.0f;
    this_car->yaw_cos = 1.0f;
    angle = player_box_heading(HALF_TURN_PLAYER_IN);
    sine = sine_of(angle);
    cosine = cosine_of(angle);
    if (reach_box()) {
        stop_in_box();
        /* The crew starts once the car stands level, or after a while. */
        if (LEVEL_GROUND < (f64)this_car->ground_normal_y || --this_racer->mistake_delay <= 0)
            this_racer->pit_view += 1;
    } else if (reach < PIT_LANE_LENGTH) {
        if (this_car->speed > PIT_LANE_SPEED) brake_in_pit_lane();
        else creep_in_pit_lane();
    }
    update_engine();
}

/* Hides the car's own wheel while the crew has it off. */
static void show_wheel(s32 off) {
    if (off == 0) parts[part_index].flags &= ~PART_HIDDEN;
    else parts[part_index].flags |= PART_HIDDEN;
}

static void player_stands_in_box(void) {
    const u32 player = (u32)(now_channel - 1);
    stand_level();
    third_index = race_reversed == 0 ? now_channel : 2 - now_channel;
    this_car->position_x = pit_place(race_circuit, third_index)->x;
    this_car->position_y = (pit_lift_height[now_channel - 1] * 2.0f) + pit_place(race_circuit, third_index)->y + 3.0f;
    this_car->position_z = pit_place(race_circuit, third_index)->z;
    this_car->velocity_y = 0.0f;
    /* The car's parts start with the front wheels, near side first. */
    part_index = this_car->first_part;
    show_wheel(pit_wheel_off(PIT_WHEEL_FRONT_NEAR, player));
    part_index = parts[part_index].next_part;
    show_wheel(pit_wheel_off(PIT_WHEEL_FRONT_FAR, player));
    part_index = parts[part_index].next_part;
    show_wheel(pit_wheel_off(PIT_WHEEL_REAR_NEAR, player));
    part_index = parts[part_index].next_part;
    show_wheel(pit_wheel_off(PIT_WHEEL_REAR_FAR, player));
    row = vehicles[this_car->linked_object].linked_object;      /* the shadow */
    block_index = vehicles[row].matrix_block;
    fit_shadow_to_ground(now_vehicle, block_index);
    if (pit_finished[now_channel - 1] != 0) this_racer->pit_view += 1;
    this_racer->spin_surface[1] = -1;
    this_racer->spin_surface[0] = -1;
    this_racer->slide_surface[3] = -1;
    this_racer->slide_surface[2] = -1;
    this_racer->slide_surface[1] = -1;
    this_racer->slide_surface[0] = -1;
    update_player_tire_sounds(now_vehicle);
}

static void player_drives_out(void) {
    angle = player_box_heading(HALF_TURN_PLAYER_OUT);
    sine = sine_of(angle);
    cosine = cosine_of(angle);
    part_index = this_car->first_part;
    show_wheel(0);
    for (s32 wheel = 1; wheel < WHEELS; ++wheel) {
        part_index = parts[part_index].next_part;
        show_wheel(0);
    }
    if (out_of_pit_lane()) {
        this_racer->pit_view = PIT_VIEW_OFF;
        camera_heading[now_channel] = 0;
    }
    drive_out_of_box();
}

static void update_player_in_pits(void) {
    update_waypoint_progress();
    if (pause_menu == PAUSE_OFF) {
        camera_heading[now_channel] = race_reversed == 0 ? PIT_CAMERA_HEADING : PIT_CAMERA_HEADING_REVERSED;
        camera_distance[now_channel] = player_count < 2 ? PIT_CAMERA_DISTANCE : PIT_CAMERA_DISTANCE_SPLIT;
    }
    switch (this_racer->pit_view) {
    case PIT_VIEW_IN: player_drives_in(); break;
    case PIT_VIEW_BOX: player_stands_in_box(); break;
    case PIT_VIEW_OUT: player_drives_out(); break;
    }
}

static void update_player(void) {
    now_channel = this_car->channel;
    row = now_channel - 1;
    selected_pad = &controller_pads[row];
    if (race_mode == MODE_DEMO) {
        update_waypoint_progress();
        if (race_phase >= PHASE_RACING) drive_computer_car();
        update_engine();
    } else if (this_racer->status == RACER_FINISHED) {
        update_finished_player();
    } else if (this_racer->pit_view == PIT_VIEW_OFF) {
        drive_player_car(now_channel - 1);
    } else {
        update_player_in_pits();
    }
}

/* Whether the scene drew a segment of the track in the last frame. */
static s32 segment_was_drawn(s16 segment) {
    scratch = segment;
    counter = 0;
    do {
        fourth_index = drawn_segments[counter];
        counter += 1;
        if (fourth_index == -1) return 0;
    } while (scratch != fourth_index);
    return 1;
}

static f32 computer_box_heading(f64 half_turn) {
    if (race_reversed == 0) return pit_place(race_circuit, third_index)->heading;
    return (f32)((f64)pit_place(race_circuit, third_index)->heading + half_turn);
}

static void computer_drives_in(void) {
    this_car->yaw_sin = 0.0f;
    this_car->yaw_cos = 1.0f;
    angle = computer_box_heading(HALF_TURN_COMPUTER_IN);
    sine = sine_of(angle);
    this_car->facing_x = sine;
    cosine = cosine_of(angle);
    this_car->facing_z = cosine;
    if (reach_box()) {
        stop_in_box();
        pit_stop_turn += 1;
        if (pit_stop_turn >= PIT_STOP_LENGTHS) pit_stop_turn = 0;
        this_racer->mistake_delay = pit_stop_ticks[pit_stop_turn];
        work = (f32)((100.0 - (f64)this_racer->fuel) * TICKS_PER_FUEL_PERCENT);
        this_racer->mistake_delay += (s16)(s32)work;
        this_racer->pit_view += 1;
    } else if (reach < PIT_LANE_LENGTH && this_car->speed > PIT_LANE_SPEED) {
        brake_in_pit_lane();
    } else {
        show_released_brake_part();
        creep_in_pit_lane();
    }
    update_engine();
}

static void computer_stands_in_box(void) {
    f32 front, rear;
    stand_level();
    stop_in_box();
    this_racer->mistake_delay -= 1;
    if (this_racer->mistake_delay > 0) return;
    this_racer->fuel = 100.0f;
    row = (s16)this_car->category;
    front = front_tire_new(row, race_difficulty);
    rear = rear_tire_new(row, race_difficulty);
    if (race_difficulty == 0) {
        front = (f32)((f64)front * NOVICE_FRONT_GRIP);
        rear = (f32)((f64)rear * NOVICE_REAR_GRIP);
    }
    this_car->tire_grip[1] = front;
    this_car->tire_grip[0] = front;
    this_car->tire_grip[3] = rear;
    this_car->tire_grip[2] = rear;
    this_racer->pit_view += 1;
    this_racer->pit_wanted = 0;
    this_racer->status = RACER_RUNNING;
    this_racer->mistake_delay = (this_racer->rank << 5) + mistake_interval[race_difficulty];
}

static void computer_drives_out(void) {
    angle = computer_box_heading(HALF_TURN_COMPUTER_OUT);
    sine = sine_of(angle);
    cosine = cosine_of(angle);
    if (out_of_pit_lane()) {
        this_racer->pit_view = PIT_VIEW_OFF;
        pit_box_channel[third_index] = 0;
    }
    drive_out_of_box();
}

static void update_computer_car(void) {
    now_channel = this_car->channel - PLAYERS_MOST;
    this_car->flags &= ~OBJECT_FIXED;
    if (segment_was_drawn(sectors[this_racer->sector].segment)) this_car->flags |= OBJECT_FIXED;
    update_waypoint_progress();
    if (this_racer->pit_view == PIT_VIEW_OFF) {
        if (race_phase >= PHASE_RACING) drive_computer_car();
        update_engine();
    } else {
        /* The original counts the waypoints a second time here. */
        update_waypoint_progress();
        /* A car without a box would leave the number one past the last. */
        third_index = 0;
        while (pit_box_channel[third_index] != now_channel) {
            third_index += 1;
            if (third_index >= PIT_BOXES) break;
        }
        switch (this_racer->pit_view) {
        case PIT_VIEW_IN: computer_drives_in(); break;
        case PIT_VIEW_BOX: computer_stands_in_box(); break;
        case PIT_VIEW_OUT: computer_drives_out(); break;
        }
    }
    delta_x = this_car->position_x - camera_x[1];
    delta_y = this_car->position_y - camera_y[1];
    delta_z = this_car->position_z - camera_z[1];
    reach = square_root((delta_x * delta_x) + (delta_y * delta_y) + (delta_z * delta_z));
    if (reach < nearest_distance) {
        nearest_distance = reach;
        nearest_racer = now_channel;
    }
}

/* The banner over the finish line and the moving scenery are drawn while their
 * segment of the track is. Their category is that segment. */
static void update_banner(void) {
    this_car->flags &= ~OBJECT_FIXED;
    if (segment_was_drawn((s16)this_car->category)) this_car->flags |= OBJECT_FIXED;
}

static void update_moving_scenery(void) {
    this_car->flags &= ~OBJECT_MOVING;
    if (!segment_was_drawn((s16)this_car->category)) return;
    this_car->flags |= OBJECT_MOVING;
    this_car->texture_v -= 6;
}

/* Expanded participants use AI behavior even with the channels of the banner
 * and the scenery. */
static s32 is_added_car(u16 channel) {
    return channel >= CHANNEL_BANNER && now_vehicle >= 0 && now_vehicle < VEHICLE_SLOTS &&
           (this_car->flags & CAR_IN_RACE);
}

__attribute__((section(".recomp_patch")))
void update_vehicles(s16 first_vehicle) {
    now_vehicle = first_vehicle;
    default_rows = shadow_shape;
    for (; now_vehicle != NO_OBJECT; now_vehicle = this_car->previous_object) {
        const u16 channel = (u16)this_car->channel;
        steering_work = 0;
        if (channel >= 1 && channel <= PLAYERS_MOST) update_player();
        else if ((channel > PLAYERS_MOST && channel < CHANNEL_BANNER) || is_added_car(channel)) update_computer_car();
        else if (channel == CHANNEL_BANNER) update_banner();
        else if (channel == CHANNEL_SCENERY) update_moving_scenery();
    }
}

#ifndef LAMBO_GUEST_VANILLA
/* A later tick of an update: the cars that the first one moved go on. */
void continue_vehicles(s16 first_vehicle) {
    now_vehicle = first_vehicle;
    default_rows = shadow_shape;
    for (; now_vehicle != NO_OBJECT; now_vehicle = this_car->previous_object) {
        const s16 channel = this_car->channel;
        if (ticking[now_vehicle].moves == CAR_RESTS) continue;
        now_channel = channel <= PLAYERS_MOST ? channel : (s16)(channel - PLAYERS_MOST);
        if (ticking[now_vehicle].moves == CAR_IS_STEERED) {
            selected_pad = &controller_pads[now_channel - 1];
            press_throttle(now_channel - 1);
            press_brake(now_channel - 1);
            turn_steering_wheel(now_channel - 1);
            continue_engine();
            if (is_last_tick()) lambo_vehicle_observe(3, 0, 0);
            continue;
        }
        if (channel <= PLAYERS_MOST && race_mode != MODE_DEMO && this_racer->status == RACER_FINISHED)
            turn_finish_camera();
        continue_engine();
    }
}
#endif
