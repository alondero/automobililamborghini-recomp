#include "vehicle_update.h"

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
                demand += 10;
                if (demand > target) demand = target;
            } else if (demand > target) {
                demand -= 10;
                if (demand < target) demand = target;
            }
            vehicle->throttle_demand = (s16)demand;
        }
    }
    if (sample & INPUT_PROBE) lambo_vehicle_observe(0, 0, sample);
}

/* No brake button is down, so the pedal brakes, or nothing does. It asks for the
 * brakes as the button does: the lamp, the latch and the force stay in step, and the
 * force carries on from the button's. Pedal force rises by one unit an update. */
static void brake_with_pedal(u32 sample) {
    Vehicle* vehicle = &vehicles[now_vehicle];
    f32 target = sample & INPUT_ANALOG ? ((f32)(sample & 0xffffu) / 65535.0f) * 16.0f : 0.0f;
    if (!(target > 0.0f)) {
        show_released_brake_part();
        return;
    }
    f32 demand = vehicle->brake_latch & 0x7fff ? vehicle->brake_demand + 1.0f : 1.0f;
    show_pressed_brake_part();
    vehicle->brake_demand = demand < target ? demand : target;
}

static s32 player_one_steering(void) {
    return now_channel == 1 && selected_pad == &controller_pads[0] &&
        control_scheme(0) != SCHEME_WHEEL && now_vehicle >= 0;
}

static s32 steering_shape_query(s8 raw, s32 direct, s32 advance) {
    return (s32)lambo_vehicle_input((((u32)(advance != 0)) << 17) |
        (((u32)(direct != 0)) << 16) | (((u32)(raw & 0xff)) << 8), 3);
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

static void steering_direct(void) {
    u32 settings = lambo_vehicle_input(0, 2);
    if (!player_one_steering()) return;
    s16 authored = steering_work;
    if (settings & 256u) {
        s32 raw = controller_pads[0].stick_x;
        s32 magnitude;
        s32 index;
        s32 curve;
        if ((settings & 512u) != 0) raw = steering_shape_query((s8)raw, 1, 0);
        magnitude = raw < 0 ? -raw : raw;
        index = magnitude - (s32)(settings & 255u);
        if (index > 61) index = 61;
        curve = raw == 0 || index < 0 ? 0 : (race_difficulty != 0 ?
            expert_steering_curve[index] : novice_steering_curve[index]);
        steering_work = (s16)(raw < 0 ? -curve : curve);
        vehicles[now_vehicle].steering_accumulator = steering_work;
    }
    lambo_vehicle_observe(2, authored, settings);
}

/* Recovered USA linked-object update. Calls retain their original ordering.
 * Arithmetic casts preserve the original halfword stores and float rounding. */
__attribute__((section(".recomp_patch")))
void update_vehicles(s16 first_vehicle) {
    /* Original stack+0x3e sentinel: initialized to -1, never assigned again
     * and never exposed to a callee. Retained with the authored loop branch. */
    s16 next_vehicle_override;
    s16 throttle_previous = 0;
    s32 throttle_captured = 0;
    Racer *racer_record_1;
    Racer *racer_record_6;
    Racer *racer_record_7;
    RaceTime *result;
    Racer *racer_record_9;
    Racer *racer_record_10;
    Vehicle *vehicle_record_2;
    Vehicle *vehicle_record_3;
    Vehicle *vehicle_record_10;
    Vehicle *vehicle_record_12;
    Vehicle *vehicle_record_17;
    Vehicle *vehicle_record_18;
    Vehicle *vehicle_record_20;
    Vehicle *vehicle_record_28;
    Vehicle *vehicle_record_29;
    Vehicle *vehicle_record_30;
    f32 *float_field_1;
    f32 float_value_1;
    f32 float_value_2;
    f32 float_value_3;
    f32 float_value_4;
    f32 float_value_5;
    f32 float_value_6;
    s16 signed_value_2;
    s16 signed_value_3;
    s16 signed_value_4;
    s16 signed_value_5;
    s16 signed_value_6;
    s16 signed_value_7;
    s16 signed_value_8;
    s16 signed_value_9;
    s16 signed_value_10;
    s16 signed_value_11;
    s16 signed_value_12;
    s16 signed_value_13;
    s16 signed_value_14;
    s16 signed_value_15;
    s16 signed_value_16;
    s16 signed_value_17;
    s16 signed_value_18;
    s16 signed_value_19;
    s16 signed_value_20;
    s16 signed_value_21;
    s16 signed_value_22;
    s16 signed_value_23;
    s16 signed_value_24;
    s16 signed_value_25;
    s16 signed_value_26;
    s16 signed_value_27;
    s16 signed_value_28;
    s16 signed_value_29;
    s32 integer_value_1;
    s32 integer_value_2;
    u16 unsigned_value_1;
    u16 unsigned_value_2;
    Part *wheel_part_1;
    Part *wheel_part_2;
    Part *wheel_part_3;
    Part *wheel_part_4;
    Part *wheel_part_5;
    Part *wheel_part_6;
    Part *wheel_part_7;
    Part *wheel_part_8;
    Part *wheel_part_9;
    Part *wheel_part_10;
    Part *wheel_part_11;
    Part *wheel_part_12;

    now_vehicle = first_vehicle;
    default_rows = shadow_shape;
    if (now_vehicle != -1) {
        do {
            next_vehicle_override = -1;
            throttle_captured = 0;
            steering_work = 0;
            unsigned_value_1 = (u16) vehicles[now_vehicle].channel;
            /* Expanded participants use AI behavior even with channels >=13;
             * authored scenery retains cases 13/14. */
            if (unsigned_value_1 >= 13 && now_vehicle >= 0 &&
                now_vehicle < 64 &&
                (vehicles[now_vehicle].flags & 8)) unsigned_value_1 = 5;
            switch (unsigned_value_1) {
            /* Human channels share controller and race-state processing. */
            case 1:
            case 2:
            case 3:
            case 4:
                now_channel = vehicles[now_vehicle].channel;
                update_scratch_index = now_channel - 1;
                selected_pad = &controller_pads[update_scratch_index];
                if (race_mode == MODE_DEMO) {
                    update_waypoint_progress();
                    if (race_phase >= PHASE_RACING) {
                        drive_computer_car();
                    }
                    update_engine();
                } else if (racers[now_channel].status == RACER_FINISHED) {
                    if (camera_heading[now_channel] != 0xB4) {
                        camera_heading[now_channel] += 4;
                        if (camera_heading[now_channel] >= 0xB5) {
                            camera_heading[now_channel] = 0xB4;
                        }
                    }
                    if ((s32) camera_distance[now_channel] < 0x64) {
                        camera_distance[now_channel] = 0x1F4;
                    }
                    if ((s32) camera_distance[now_channel] < D_8008934C[player_count]) {
                        camera_distance[now_channel] += 0x19;
                    }
                    if (D_8008934C[player_count] < (s32) camera_distance[now_channel]) {
                        camera_distance[now_channel] -= 0x19;
                    }
                    if (racers[now_channel].place != 1) {
                        notice[now_channel] = 8;
                    } else {
                        notice[now_channel] = 6;
                    }
                    notice_ticks[now_channel] = 0x258;
                    drive_computer_car();
                    update_waypoint_progress();
                    update_engine();
                } else if (racers[now_channel].pit_view == 0) {
                    if (control_scheme(now_channel - 1) == SCHEME_WHEEL) {
                        if ((pressed_buttons(update_scratch_index) & 4) && (camera_view[now_channel] < 3)) {
                            consumed_buttons(update_scratch_index) |= 4;
                            pressed_buttons(update_scratch_index) &= ~4;
                            camera_view[now_channel] += 1;
                            if ((player_count >= 3) && (camera_view[now_channel] & 1)) {
                                camera_view[now_channel] = 2;
                            }
                        }
                        if ((pressed_buttons(update_scratch_index) & 8) && (camera_view[now_channel] != 0)) {
                            consumed_buttons(update_scratch_index) |= 8;
                            pressed_buttons(update_scratch_index) &= ~8;
                            camera_view[now_channel] -= 1;
                            if ((player_count >= 3) && (camera_view[now_channel] & 1)) {
                                camera_view[now_channel] = 0;
                            }
                        }
                    } else {
                        if ((pressed_buttons(update_scratch_index) & 0x400) && (camera_view[now_channel] < 3)) {
                            consumed_buttons(update_scratch_index) |= 0x400;
                            pressed_buttons(update_scratch_index) &= ~0x400;
                            camera_view[now_channel] += 1;
                            if ((player_count >= 3) && (camera_view[now_channel] & 1)) {
                                camera_view[now_channel] = 2;
                            }
                        }
                        if ((pressed_buttons(update_scratch_index) & 0x800) && (camera_view[now_channel] != 0)) {
                            consumed_buttons(update_scratch_index) |= 0x800;
                            pressed_buttons(update_scratch_index) &= ~0x800;
                            camera_view[now_channel] -= 1;
                            if ((player_count >= 3) && (camera_view[now_channel] & 1)) {
                                camera_view[now_channel] = 0;
                            }
                        }
                    }
                    camera_heading[now_channel] = 0;
                    if ((race_mode == MODE_ARCADE) && (arcade_time == 0)) {
                        vehicles[now_vehicle].throttle_demand = 0;
                        if (vehicles[now_vehicle].speed < 0xA) {
                            vehicles[now_vehicle].speed = 0;
                            if (player_count == 2) {
                                if ((racers[1].status == RACER_FINISHED) || (racers[2].status == RACER_FINISHED)) {
                                    if (racers[now_channel].status != RACER_FINISHED) {
                                        notice[now_channel] = 0xA;
                                        notice_ticks[now_channel] = 0x258;
                                        if (race_phase != PHASE_FINISHED) {
                                            race_phase = PHASE_FINISHED;
                                            phase_timer = 0x96;
                                            racer_record_7 = &racers[now_channel];
                                            racer_record_7->place = racer_record_7->rank;
                                            result = round_time(now_channel - 1, race_round);
                                            result->field[3] = -1;
                                            result->field[1] = result->field[2] = result->field[3];
                                        }
                                    }
                                } else if ((vehicles[vehicle_of_channel[1]].speed == 0) && (vehicles[vehicle_of_channel[2]].speed == 0)) {
                                    if (race_phase != PHASE_TIME_OUT) {
                                        race_phase = PHASE_TIME_OUT;
                                        phase_timer = 0x96;
                                    }
                                    notice[now_channel] = 9;
                                    notice_ticks[now_channel] = 0x258;
                                }
                            } else {
                                if (race_phase != PHASE_TIME_OUT) {
                                    race_phase = PHASE_TIME_OUT;
                                    phase_timer = 0x96;
                                }
                                notice[now_channel] = 9;
                                notice_ticks[now_channel] = 0x258;
                            }
                        } else if ((player_count == 2) && ((racers[1].status == RACER_FINISHED) || (racers[2].status == RACER_FINISHED)) && (racers[now_channel].status != RACER_FINISHED)) {
                            notice[now_channel] = 0xA;
                            notice_ticks[now_channel] = 0x258;
                            racers[now_channel].status = RACER_TIMED_OUT;
                        }
                    } else if (control_scheme(now_channel - 1) == SCHEME_WHEEL) {
                        if (race_phase >= PHASE_RACING) {
                            scratch = (s16) selected_pad->stick_y;
                            if (scratch > 0) {
                                signed_value_18 = scratch - 7;
                                scratch = signed_value_18;
                                if (signed_value_18 < 0) {
                                    scratch = 0;
                                } else if (scratch >= 0x41) {
                                    scratch = 0x40;
                                }
                                scratch = (s16) (s32) ((f64) (f32) scratch * 1.5625);
                                signed_value_22 = scratch - vehicles[now_vehicle].throttle_demand;
                                scratch = signed_value_22;
                                if (signed_value_22 > 0) {
                                    if (scratch >= 0xB) {
                                        scratch = 0xA;
                                    }
                                } else if (scratch < -0xA) {
                                    scratch = -0xA;
                                }
                                vehicles[now_vehicle].throttle_demand += scratch;
                            } else {
                                vehicles[now_vehicle].throttle_demand = 0;
                            }
                        } else {
                            vehicles[now_vehicle].throttle_demand = 0;
                        }
                    } else if ((throttle_previous = vehicles[now_vehicle].throttle_demand,
                        throttle_captured = (lambo_vehicle_input(now_channel - 1, 0) &
                            (INPUT_ANALOG | INPUT_PROBE)) != 0,
                        selected_pad->buttons & BUTTONS_THROTTLE)) {
                        vehicle_record_17 = &vehicles[now_vehicle];
                        signed_value_2 = vehicle_record_17->throttle_demand + 0xA;
                        vehicle_record_17->throttle_demand = signed_value_2;
                        if (racers[now_channel].pace_whole < signed_value_2) {
                            vehicles[now_vehicle].throttle_demand = racers[now_channel].pace_whole;
                        }
                    } else {
                        vehicles[now_vehicle].throttle_demand -= 0xA;
                        if (vehicles[now_vehicle].throttle_demand < 0) {
                            vehicles[now_vehicle].throttle_demand = 0;
                        }
                    }
                    apply_throttle(throttle_previous, throttle_captured);
                    if (vehicles[now_vehicle].manual_gearbox != 0) {
                        if (control_scheme(now_channel - 1) == SCHEME_WHEEL) {
                            signed_value_28 = pressed_buttons(update_scratch_index) & 0x810;
                            scratch = signed_value_28;
                            if (signed_value_28 != 0) {
                                consumed_buttons(update_scratch_index) |= scratch;
                                pressed_buttons(update_scratch_index) &= ~scratch;
                                vehicle_record_18 = &vehicles[now_vehicle];
                                if (engines[vehicle_record_18->category].top_gear != vehicle_record_18->gear) {
                                    vehicles[now_vehicle].gear += 1;
                                }
                            }
                            signed_value_23 = pressed_buttons(update_scratch_index) & 0x420;
                            scratch = signed_value_23;
                            if (signed_value_23 != 0) {
                                consumed_buttons(update_scratch_index) |= scratch;
                                pressed_buttons(update_scratch_index) &= ~scratch;
                                if (vehicles[now_vehicle].gear >= 2) {
                                    vehicles[now_vehicle].gear -= 1;
                                }
                            }
                        } else {
                            if (pressed_buttons(update_scratch_index) & 0x10) {
                                consumed_buttons(update_scratch_index) |= 0x10;
                                pressed_buttons(update_scratch_index) &= ~0x10;
                                vehicle_record_28 = &vehicles[now_vehicle];
                                if (engines[vehicle_record_28->category].top_gear != vehicle_record_28->gear) {
                                    vehicles[now_vehicle].gear += 1;
                                }
                            }
                            if (pressed_buttons(update_scratch_index) & 4) {
                                consumed_buttons(update_scratch_index) |= 4;
                                pressed_buttons(update_scratch_index) &= ~4;
                                if (vehicles[now_vehicle].gear >= 2) {
                                    vehicles[now_vehicle].gear -= 1;
                                }
                            }
                        }
                    }
                    if (control_scheme(now_channel - 1) == SCHEME_WHEEL) {
                        if (selected_pad->buttons & 0x2000) {
                            vehicles[now_vehicle].brake_latch |= 0x8000;
                        } else {
                            vehicles[now_vehicle].brake_latch &= 0x7FFF;
                        }
                    } else if (selected_pad->buttons & 1) {
                        vehicles[now_vehicle].brake_latch |= 0x8000;
                    } else {
                        vehicles[now_vehicle].brake_latch &= 0x7FFF;
                    }
                    u32 brake_sample = lambo_vehicle_input(now_channel - 1, 1);
                    if (control_scheme(now_channel - 1) == SCHEME_WHEEL) {
                        if (selected_pad->stick_y < -7) {
                            show_pressed_brake_part();
                            signed_value_27 = -7 - selected_pad->stick_y;
                            scratch = signed_value_27;
                            if (signed_value_27 >= 0x41) {
                                scratch = 0x40;
                            }
                            work = (f32) ((f64) (f32) scratch * 0.015625);
                            vehicles[now_vehicle].brake_demand = (f32) (s16) (s32) ((f64) work * 16.0);
                        } else if (racers[now_channel].status == RACER_TIMED_OUT) {
                            show_pressed_brake_part();
                            vehicles[now_vehicle].brake_demand = 16.0f;
                        } else {
                            brake_with_pedal(brake_sample);
                        }
                    } else if ((selected_pad->buttons & 0x4000) || (racers[now_channel].status == RACER_TIMED_OUT)) {
                        if (!(vehicles[now_vehicle].brake_latch & 0x7FFF)) {
                            vehicles[now_vehicle].brake_demand = 1.0f;
                        }
                        show_pressed_brake_part();
                        vehicle_record_12 = &vehicles[now_vehicle];
                        vehicle_record_12->brake_demand = (f32) ((f64) vehicle_record_12->brake_demand + 1.0);
                        if ((f64) vehicles[now_vehicle].brake_demand > 16.0) {
                            vehicles[now_vehicle].brake_demand = 16.0f;
                        }
                    } else {
                        brake_with_pedal(brake_sample);
                    }
                    if (brake_sample & INPUT_PROBE) lambo_vehicle_observe(1, 0, brake_sample);
                    if (control_scheme(now_channel - 1) == SCHEME_CONTROLLER) {
                        unsigned_value_2 = selected_pad->buttons;
                        if ((unsigned_value_2 & BUTTONS_THROTTLE) && (unsigned_value_2 & 0x4000)) {
                            vehicles[now_vehicle].clutch = 1;
                        } else {
                            vehicles[now_vehicle].clutch = 0;
                        }
                        if (race_phase < PHASE_RACING) {
                            vehicles[now_vehicle].clutch = 1;
                        }
                    }
                    steering_work = steering_raw(selected_pad->stick_x);
                    if (control_scheme(now_channel - 1) != SCHEME_WHEEL) {
                        if (pit_stops_enabled != 0) {
                            third_index = vehicles[now_vehicle].category;
                            vehicle_record_29 = &vehicles[now_vehicle];
                            work = (f32) ((f64) (vehicle_record_29->tire_grip[1] + vehicle_record_29->tire_grip[0]) * 0.5);
                            work = (f32) (1.0 - ((1.0 - (f64) (front_tire_new(third_index, race_difficulty) / work)) * D_DBL_8008D9D0));
                        } else {
                            work = 1.0f;
                        }
                        if (D_800A3A16[now_channel] == 0) {
                            if (steering_work >= 0) {
                                signed_value_29 = steering_work - 4;
                                steering_work = signed_value_29;
                                if (signed_value_29 < 0) {
                                    steering_work = 0;
                                } else {
                                    if (steering_work >= 0x3E) {
                                        steering_work = 0x3D;
                                    }
                                    if (race_difficulty != 0) {
                                        steering_work = expert_steering_curve[steering_work];
                                    } else {
                                        steering_work = novice_steering_curve[steering_work];
                                    }
                                }
                            } else {
                                steering_work = -steering_work;
                                signed_value_21 = steering_work - 4;
                                steering_work = signed_value_21;
                                if (signed_value_21 < 0) {
                                    steering_work = 0;
                                } else {
                                    if (steering_work >= 0x3E) {
                                        steering_work = 0x3D;
                                    }
                                    if (race_difficulty != 0) {
                                        steering_work = -expert_steering_curve[steering_work];
                                    } else {
                                        steering_work = -novice_steering_curve[steering_work];
                                    }
                                }
                            }
                            steering_work = (s16) (s32) ((f32) steering_work * work);
                        } else {
                            if (steering_work >= 0) {
                                signed_value_19 = steering_work - 4;
                                steering_work = signed_value_19;
                                if (signed_value_19 < 0) {
                                    steering_work = 0;
                                } else if (steering_work >= 0x3C) {
                                    if (steering_hold[now_channel] < 0) {
                                        steering_hold[now_channel] = D_8008933C[race_difficulty];
                                    } else if (steering_hold[now_channel] >= vehicles[now_vehicle].steering_accumulator) {
                                        steering_hold[now_channel] += D_80089340[race_difficulty];
                                        signed_value_3 = steering_hold[now_channel];
                                        steering_work = signed_value_3;
                                        if (D_80089338[race_difficulty] < signed_value_3) {
                                            signed_value_4 = D_80089338[race_difficulty];
                                            steering_hold[now_channel] = signed_value_4;
                                            steering_work = signed_value_4;
                                        }
                                    } else {
                                        steering_work = D_8008933C[race_difficulty];
                                    }
                                } else if (steering_hold[now_channel] < 0) {
                                    steering_work = 0;
                                    steering_hold[now_channel] = 0;
                                } else if (D_8008933C[race_difficulty] < steering_hold[now_channel]) {
                                    steering_hold[now_channel] -= (D_80089340[race_difficulty] * 2);
                                    steering_work = steering_hold[now_channel];
                                } else {
                                    integer_value_1 = (s32) (D_FLT_80089344[race_difficulty] * (f32) steering_work);
                                    steering_work = (s16) integer_value_1;
                                    steering_hold[now_channel] = (s16) integer_value_1;
                                }
                            } else {
                                signed_value_14 = steering_work + 4;
                                steering_work = signed_value_14;
                                if (signed_value_14 > 0) {
                                    steering_work = 0;
                                } else if (steering_work < -0x3B) {
                                    if (steering_hold[now_channel] > 0) {
                                        signed_value_15 = D_8008933C[race_difficulty] * -1;
                                        steering_hold[now_channel] = signed_value_15;
                                        steering_work = signed_value_15;
                                    } else if (vehicles[now_vehicle].steering_accumulator >= steering_hold[now_channel]) {
                                        steering_hold[now_channel] -= D_80089340[race_difficulty];
                                        signed_value_5 = steering_hold[now_channel];
                                        steering_work = signed_value_5;
                                        if (signed_value_5 < -D_80089338[race_difficulty]) {
                                            signed_value_9 = D_80089338[race_difficulty] * -1;
                                            steering_hold[now_channel] = signed_value_9;
                                            steering_work = signed_value_9;
                                        }
                                    } else {
                                        steering_work = -D_8008933C[race_difficulty];
                                    }
                                } else if (steering_hold[now_channel] > 0) {
                                    steering_work = 0;
                                    steering_hold[now_channel] = 0;
                                } else if (steering_hold[now_channel] < -D_8008933C[race_difficulty]) {
                                    steering_hold[now_channel] += (D_80089340[race_difficulty] * 2);
                                    steering_work = steering_hold[now_channel];
                                } else {
                                    integer_value_2 = (s32) (D_FLT_80089344[race_difficulty] * (f32) steering_work);
                                    steering_work = (s16) integer_value_2;
                                    steering_hold[now_channel] = (s16) integer_value_2;
                                }
                            }
                            steering_work = (s16) (s32) ((f32) steering_work * work);
                        }
                        scratch = steering_work - vehicles[now_vehicle].steering_accumulator;
                        if (steering_rate[race_difficulty] < scratch) {
                            steering_work = steering_rate[race_difficulty] + vehicles[now_vehicle].steering_accumulator;
                        }
                        if (scratch < -steering_rate[race_difficulty]) {
                            steering_work = vehicles[now_vehicle].steering_accumulator - steering_rate[race_difficulty];
                        }
                        vehicles[now_vehicle].steering_accumulator = steering_work;
                    } else {
                        if (steering_work >= 0) {
                            signed_value_20 = steering_work - 7;
                            steering_work = signed_value_20;
                            if (signed_value_20 < 0) {
                                steering_work = 0;
                            }
                            if (steering_work >= 0x3D) {
                                steering_work = 0x3C;
                            }
                        } else {
                            signed_value_12 = steering_work + 7;
                            steering_work = signed_value_12;
                            if (signed_value_12 > 0) {
                                steering_work = 0;
                            }
                            if (steering_work < -0x3C) {
                                steering_work = -0x3C;
                            }
                        }
                        steering_work = (s16) ((s16) steering_work >> 1);
                    }
                    if (vehicles[now_vehicle].speed >= 0x3D) {
                        local_x = vehicles[now_vehicle].facing_x;
                        local_z = vehicles[now_vehicle].facing_z;
                        angle = (f32) ((f64) vehicles[now_vehicle].steering_demand * D_DBL_8008D9D8);
                        sine = sine_of(angle);
                        cosine = cosine_of(angle);
                        tangent_x = (local_x * cosine) + (local_z * sine);
                        tangent_z = (local_z * cosine) - (local_x * sine);
                        delta_x = vehicles[now_vehicle].velocity_x;
                        delta_z = vehicles[now_vehicle].velocity_z;
                        float_value_5 = (delta_x * tangent_x) + (delta_z * tangent_z);
                        work = float_value_5;
                        if (float_value_5 < 0.0f) {
                            work = -work;
                        }
                        scratch = (s16) (s32) ((f64) work * D_DBL_8008D9E0);
                        steering_work = (s16) (s32) (D_FLT_8008926C[scratch] * (f32) steering_work);
                    }
                    steering_direct();
                    vehicles[now_vehicle].steering_demand = steering_work;
                    update_waypoint_progress();
                    update_engine();
                    /* Read-only feedback after the human physics update. */
                    lambo_vehicle_observe(3, 0, 0);
                } else {
                    update_waypoint_progress();
                    if (pause_menu == 0) {
                        if (race_reversed == 0) {
                            camera_heading[now_channel] = 0x3C;
                        } else {
                            camera_heading[now_channel] = 0x78;
                        }
                        if (player_count < 2) {
                            camera_distance[now_channel] = 0x384;
                        } else {
                            camera_distance[now_channel] = 0x4B0;
                        }
                    }
                    signed_value_6 = racers[now_channel].pit_view;
                    switch (signed_value_6) {
                    case 1:
                        D_8020FBCB[now_channel] = 1;
                        vehicles[now_vehicle].yaw_sin = 0.0f;
                        vehicles[now_vehicle].yaw_cos = 1.0f;
                        if (race_reversed == 0) {
                            third_index = now_channel;
                            angle = pit_place(race_circuit, third_index)->heading;
                        } else {
                            third_index = 2 - now_channel;
                            angle = (f32) ((f64) pit_place(race_circuit, third_index)->heading + D_DBL_8008D9E8);
                        }
                        sine = sine_of(angle);
                        cosine = cosine_of(angle);
                        delta_x = pit_place(race_circuit, third_index)->x - vehicles[now_vehicle].position_x;
                        delta_z = pit_place(race_circuit, third_index)->z - vehicles[now_vehicle].position_z;
                        tangent_x = vehicles[now_vehicle].velocity_x;
                        tangent_z = vehicles[now_vehicle].velocity_z;
                        float_value_1 = (delta_x * sine) + (delta_z * cosine);
                        reach = float_value_1;
                        if (float_value_1 <= square_root((tangent_x * tangent_x) + (tangent_z * tangent_z))) {
                            vehicles[now_vehicle].position_x = pit_place(race_circuit, third_index)->x;
                            vehicles[now_vehicle].position_z = pit_place(race_circuit, third_index)->z;
                            vehicle_record_30 = &vehicles[now_vehicle];
                            vehicles[now_vehicle].velocity_z = 0.0f;
                            vehicle_record_30->velocity_x = vehicle_record_30->velocity_z;
                            if ((D_DBL_8008D9F0 < (f64) vehicles[now_vehicle].ground_normal_y) || (racer_record_1 = &racers[now_channel], racer_record_1->mistake_delay -= 1, (racers[now_channel].mistake_delay <= 0))) {
                                racers[now_channel].pit_view += 1;
                            }
                        } else if (reach < 1000.0f) {
                            if (vehicles[now_vehicle].speed >= 0xB) {
                                show_pressed_brake_part();
                                vehicles[now_vehicle].brake_demand = 15.0f;
                            } else {
                                vehicles[now_vehicle].throttle_demand += 0xA;
                                if (vehicles[now_vehicle].throttle_demand >= 0x65) {
                                    vehicles[now_vehicle].throttle_demand = 0x64;
                                }
                            }
                        }
                        update_engine();
                        break;
                    case 2:
                        show_released_brake_part();
                        vehicles[now_vehicle].ground_normal_y = 1.0f;
                        vehicle_record_20 = &vehicles[now_vehicle];
                        vehicles[now_vehicle].ground_normal_z = 0.0f;
                        vehicle_record_20->ground_normal_neg_x = vehicle_record_20->ground_normal_z;
                        pose_car_on_ground(now_vehicle);
                        if (race_reversed == 0) {
                            third_index = now_channel;
                        } else {
                            third_index = 2 - now_channel;
                        }
                        vehicles[now_vehicle].position_x = pit_place(race_circuit, third_index)->x;
                        vehicles[now_vehicle].position_y = (D_FLT_80229C9C[now_channel] * 2.0f) + pit_place(race_circuit, third_index)->y + 3.0f;
                        vehicles[now_vehicle].position_z = pit_place(race_circuit, third_index)->z;
                        vehicles[now_vehicle].velocity_y = 0.0f;
                        part_index = vehicles[now_vehicle].first_part;
                        if (D_801126A1[now_channel] == 0) {
                            wheel_part_8 = &parts[part_index];
                            wheel_part_8->flags &= ~PART_HIDDEN;
                        } else {
                            wheel_part_3 = &parts[part_index];
                            wheel_part_3->flags |= PART_HIDDEN;
                        }
                        part_index = parts[part_index].next_part;
                        if (D_8011269F[now_channel] == 0) {
                            wheel_part_6 = &parts[part_index];
                            wheel_part_6->flags &= ~PART_HIDDEN;
                        } else {
                            wheel_part_12 = &parts[part_index];
                            wheel_part_12->flags |= PART_HIDDEN;
                        }
                        part_index = parts[part_index].next_part;
                        if (D_801126A5[now_channel] == 0) {
                            wheel_part_5 = &parts[part_index];
                            wheel_part_5->flags &= ~PART_HIDDEN;
                        } else {
                            wheel_part_7 = &parts[part_index];
                            wheel_part_7->flags |= PART_HIDDEN;
                        }
                        part_index = parts[part_index].next_part;
                        if (D_801126A3[now_channel] == 0) {
                            wheel_part_9 = &parts[part_index];
                            wheel_part_9->flags &= ~PART_HIDDEN;
                        } else {
                            wheel_part_4 = &parts[part_index];
                            wheel_part_4->flags |= PART_HIDDEN;
                        }
                        update_scratch_index = vehicles[vehicles[now_vehicle].linked_object].linked_object;
                        block_index = vehicles[update_scratch_index].matrix_block;
                        fit_shadow_to_ground(now_vehicle, block_index);
                        if (D_8020FBDB[now_channel] != 0) {
                            racers[now_channel].pit_view += 1;
                        }
                        racers[now_channel].spin_surface[1] = -1;
                        racer_record_9 = &racers[now_channel];
                        racer_record_9->spin_surface[0] = (s16) racer_record_9->spin_surface[1];
                        racers[now_channel].slide_surface[3] = -1;
                        racer_record_10 = &racers[now_channel];
                        signed_value_8 = racer_record_10->slide_surface[3];
                        racer_record_10->slide_surface[2] = signed_value_8;
                        racers[now_channel].slide_surface[1] = signed_value_8;
                        racers[now_channel].slide_surface[0] = signed_value_8;
                        update_player_tire_sounds(now_vehicle);
                        break;
                    case 3:
                        if (race_reversed == 0) {
                            third_index = now_channel;
                            angle = pit_place(race_circuit, third_index)->heading;
                        } else {
                            third_index = 2 - now_channel;
                            angle = (f32) ((f64) pit_place(race_circuit, third_index)->heading + D_DBL_8008D9F8);
                        }
                        sine = sine_of(angle);
                        cosine = cosine_of(angle);
                        delta_x = vehicles[now_vehicle].position_x - pit_place(race_circuit, third_index)->x;
                        delta_z = vehicles[now_vehicle].position_z - pit_place(race_circuit, third_index)->z;
                        part_index = vehicles[now_vehicle].first_part;
                        wheel_part_1 = &parts[part_index];
                        wheel_part_1->flags &= ~PART_HIDDEN;
                        part_index = parts[part_index].next_part;
                        wheel_part_10 = &parts[part_index];
                        wheel_part_10->flags &= ~PART_HIDDEN;
                        part_index = parts[part_index].next_part;
                        wheel_part_11 = &parts[part_index];
                        wheel_part_11->flags &= ~PART_HIDDEN;
                        part_index = parts[part_index].next_part;
                        wheel_part_2 = &parts[part_index];
                        wheel_part_2->flags &= ~PART_HIDDEN;
                        reach = square_root((delta_x * delta_x) + (delta_z * delta_z));
                        if (reach > 1000.0f) {
                            racers[now_channel].pit_view = 0;
                            camera_heading[now_channel] = 0;
                        }
                        vehicles[now_vehicle].gear = 1;
                        vehicles[now_vehicle].throttle_demand = 0x64;
                        drive_computer_car();
                        update_engine();
                        break;
                    }
                }
                break;
            /* AI channels use the same linked pool and service-state tables. */
            case 5:
            case 6:
            case 7:
            case 8:
            case 9:
            case 10:
            case 11:
            case 12:
                now_channel = vehicles[now_vehicle].channel - 4;
                vehicles[now_vehicle].flags &= ~1;
                scratch = sectors[racers[now_channel].sector].segment;
                counter = 0;
                signed_value_13 = drawn_segments[counter];
                fourth_index = signed_value_13;
                counter += 1;
                if ((signed_value_13 + 1) != 0) {
find_ai_visible_segment:
                    if (scratch == fourth_index) {
                        vehicles[now_vehicle].flags |= 1;
                    } else {
                        signed_value_10 = drawn_segments[counter];
                        fourth_index = signed_value_10;
                        counter += 1;
                        if ((signed_value_10 + 1) != 0) {
                            goto find_ai_visible_segment;
                        }
                    }
                }
                update_waypoint_progress();
                if (racers[now_channel].pit_view == 0) {
                    if (race_phase >= PHASE_RACING) {
                        drive_computer_car();
                    }
                    update_engine();
                } else {
                    update_waypoint_progress();
                    third_index = 0;
find_service_slot:
                    if (pit_box_channel[third_index] != now_channel) {
                        signed_value_16 = third_index + 1;
                        third_index = (u16) signed_value_16;
                        if (signed_value_16 < 3) {
                            goto find_service_slot;
                        }
                    }
                    signed_value_7 = racers[now_channel].pit_view;
                    switch (signed_value_7) {
                    case 1:
                        vehicles[now_vehicle].yaw_sin = 0.0f;
                        vehicles[now_vehicle].yaw_cos = 1.0f;
                        if (race_reversed == 0) {
                            angle = pit_place(race_circuit, third_index)->heading;
                        } else {
                            angle = (f32) ((f64) pit_place(race_circuit, third_index)->heading + D_DBL_8008DA00);
                        }
                        sine = sine_of(angle);
                        vehicles[now_vehicle].facing_x = sine;
                        cosine = cosine_of(angle);
                        vehicles[now_vehicle].facing_z = cosine;
                        delta_x = pit_place(race_circuit, third_index)->x - vehicles[now_vehicle].position_x;
                        delta_z = pit_place(race_circuit, third_index)->z - vehicles[now_vehicle].position_z;
                        tangent_x = vehicles[now_vehicle].velocity_x;
                        tangent_z = vehicles[now_vehicle].velocity_z;
                        float_value_2 = (delta_x * sine) + (delta_z * cosine);
                        reach = float_value_2;
                        if (float_value_2 <= square_root((tangent_x * tangent_x) + (tangent_z * tangent_z))) {
                            vehicles[now_vehicle].position_x = pit_place(race_circuit, third_index)->x;
                            vehicles[now_vehicle].position_z = pit_place(race_circuit, third_index)->z;
                            vehicle_record_10 = &vehicles[now_vehicle];
                            vehicles[now_vehicle].velocity_z = 0.0f;
                            vehicle_record_10->velocity_x = vehicle_record_10->velocity_z;
                            signed_value_11 = D_80099194 + 1;
                            D_80099194 = signed_value_11;
                            if (signed_value_11 >= 0xA) {
                                D_80099194 = 0;
                            }
                            racers[now_channel].mistake_delay = D_801E9EB8[D_80099194];
                            work = (f32) ((100.0 - (f64) racers[now_channel].fuel) * D_DBL_8008DA08);
                            racers[now_channel].mistake_delay += (s16) (s32) work;
                            racers[now_channel].pit_view += 1;
                        } else if (reach < 1000.0f) {
                            if (vehicles[now_vehicle].speed >= 0xB) {
                                show_pressed_brake_part();
                                vehicles[now_vehicle].brake_demand = 15.0f;
                            } else {
                                show_released_brake_part();
                                vehicles[now_vehicle].throttle_demand += 0xA;
                                if (vehicles[now_vehicle].throttle_demand >= 0x65) {
                                    vehicles[now_vehicle].throttle_demand = 0x64;
                                }
                            }
                        } else {
                            show_released_brake_part();
                            vehicles[now_vehicle].throttle_demand += 0xA;
                            if (vehicles[now_vehicle].throttle_demand >= 0x65) {
                                vehicles[now_vehicle].throttle_demand = 0x64;
                            }
                        }
                        update_engine();
                        break;
                    case 2:
                        show_released_brake_part();
                        vehicles[now_vehicle].ground_normal_y = 1.0f;
                        vehicle_record_2 = &vehicles[now_vehicle];
                        vehicles[now_vehicle].ground_normal_z = 0.0f;
                        vehicle_record_2->ground_normal_neg_x = vehicle_record_2->ground_normal_z;
                        pose_car_on_ground(now_vehicle);
                        vehicles[now_vehicle].position_x = pit_place(race_circuit, third_index)->x;
                        vehicles[now_vehicle].position_z = pit_place(race_circuit, third_index)->z;
                        vehicle_record_3 = &vehicles[now_vehicle];
                        vehicles[now_vehicle].velocity_z = 0.0f;
                        vehicle_record_3->velocity_x = vehicle_record_3->velocity_z;
                        racers[now_channel].mistake_delay -= 1;
                        if (racers[now_channel].mistake_delay <= 0) {
                            racers[now_channel].fuel = 100.0f;
                            update_scratch_index = (s16) vehicles[now_vehicle].category;
                            if (race_difficulty == 0) {
                                float_value_3 = (f32) ((f64) front_tire_new(update_scratch_index, race_difficulty) * D_DBL_8008DA10);
                                vehicles[now_vehicle].tire_grip[1] = float_value_3;
                                vehicles[now_vehicle].tire_grip[0] = float_value_3;
                                float_value_6 = (f32) ((f64) rear_tire_new(update_scratch_index, race_difficulty) * D_DBL_8008DA18);
                                vehicles[now_vehicle].tire_grip[3] = float_value_6;
                                float_field_1 = &vehicles[now_vehicle].tire_grip[2];
                            } else {
                                float_value_4 = front_tire_new(update_scratch_index, race_difficulty);
                                vehicles[now_vehicle].tire_grip[1] = float_value_4;
                                vehicles[now_vehicle].tire_grip[0] = float_value_4;
                                float_value_6 = rear_tire_new(update_scratch_index, race_difficulty);
                                vehicles[now_vehicle].tire_grip[3] = float_value_6;
                                float_field_1 = &vehicles[now_vehicle].tire_grip[2];
                            }
                            *float_field_1 = float_value_6;
                            racers[now_channel].pit_view += 1;
                            racers[now_channel].pit_wanted = 0;
                            racers[now_channel].status = RACER_RUNNING;
                            racer_record_6 = &racers[now_channel];
                            racer_record_6->mistake_delay = (racer_record_6->rank << 5) + mistake_interval[race_difficulty];
                        }
                        break;
                    case 3:
                        if (race_reversed == 0) {
                            angle = pit_place(race_circuit, third_index)->heading;
                        } else {
                            angle = (f32) ((f64) pit_place(race_circuit, third_index)->heading + D_DBL_8008DA20);
                        }
                        sine = sine_of(angle);
                        cosine = cosine_of(angle);
                        delta_x = vehicles[now_vehicle].position_x - pit_place(race_circuit, third_index)->x;
                        delta_z = vehicles[now_vehicle].position_z - pit_place(race_circuit, third_index)->z;
                        reach = square_root((delta_x * delta_x) + (delta_z * delta_z));
                        if (reach > 1000.0f) {
                            racers[now_channel].pit_view = 0;
                            pit_box_channel[third_index] = 0;
                        }
                        vehicles[now_vehicle].gear = 1;
                        vehicles[now_vehicle].throttle_demand = 0x64;
                        drive_computer_car();
                        update_engine();
                        break;
                    }
                }
                delta_x = vehicles[now_vehicle].position_x - camera_x[1];
                delta_y = vehicles[now_vehicle].position_y - camera_y[1];
                delta_z = vehicles[now_vehicle].position_z - camera_z[1];
                reach = square_root((delta_x * delta_x) + (delta_y * delta_y) + (delta_z * delta_z));
                if (reach < nearest_distance) {
                    nearest_distance = reach;
                    nearest_racer = now_channel;
                }
                break;
            /* Authored scenery visibility follows the drawn-segment list. */
            case 14:
                vehicles[now_vehicle].flags &= ~2;
                scratch = (s16) vehicles[now_vehicle].category;
                counter = 0;
                signed_value_25 = drawn_segments[counter];
                fourth_index = signed_value_25;
                counter += 1;
                if ((signed_value_25 + 1) != 0) {
find_scenery_flag_two:
                    if (scratch == fourth_index) {
                        vehicles[now_vehicle].flags |= 2;
                        vehicles[now_vehicle].texture_v -= 6;
                    } else {
                        signed_value_26 = drawn_segments[counter];
                        fourth_index = signed_value_26;
                        counter += 1;
                        if ((signed_value_26 + 1) != 0) {
                            goto find_scenery_flag_two;
                        }
                    }
                }
                break;
            case 13:
                vehicles[now_vehicle].flags &= ~1;
                scratch = (s16) vehicles[now_vehicle].category;
                counter = 0;
                signed_value_24 = drawn_segments[counter];
                fourth_index = signed_value_24;
                counter += 1;
                if ((signed_value_24 + 1) != 0) {
find_scenery_flag_one:
                    if (scratch == fourth_index) {
                        vehicles[now_vehicle].flags |= 1;
                    } else {
                        signed_value_17 = drawn_segments[counter];
                        fourth_index = signed_value_17;
                        counter += 1;
                        if ((signed_value_17 + 1) != 0) {
                            goto find_scenery_flag_one;
                        }
                    }
                }
                break;
            default:
                break;
            }
            if (next_vehicle_override > 0) {
                now_vehicle = next_vehicle_override;
            } else {
                now_vehicle = vehicles[now_vehicle].previous_object;
            }
        } while (now_vehicle != -1);
    }
}
