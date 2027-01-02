#include "race_ai.h"

/* Recovered USA computer driver, runtime 0x8002C77C..0x80030D58
 * (ROM 0x2D37C..0x31958). It runs on the game thread once for each update of a
 * computer car, now_channel and now_vehicle, and sets that car's steering,
 * throttle and brake requests:
 *
 *   1. follow the route ahead and measure how it turns
 *   2. choose a place across the track, `lane`
 *   3. look for room beside the car and for a car ahead to pass
 *   4. find the way back when the car has left its route
 *   5. steer at a point ahead, and set the throttle or brakes for the turn
 *
 * The working values stay in the shared scratch globals that the original used.
 * Float and double operation order is the original's. The host answers a few
 * questions: guest/host_settings.h. Rivals with a pace of their own also choose
 * the side to pass on with more care: docs/rivals.md.
 * Evidence: docs/race-core-source.md. */

#define SELF (&racers[now_channel])
#define CAR (&vehicles[now_vehicle])
#define route_index part_index
#define LOOK_AHEAD 5
#define SOUND_PASSED_CLOSE 0x11
#define SOUND_PASSED 0x10
#define SOUND_PASSED_FAST 0x14
#define PASS_SOUND_DELAY 0xa0
/* Drivers with a pace of their own. Places across the track are in meters. */
#define SKILL_MISTAKES 50       /* percent of skill that doubles the mistakes */
#define CAR_ROOM 3.0f           /* between the middles of two cars side by side */
#define FOLLOW_DISTANCE 14.0f   /* meters behind a car that leaves no room */
#define CRAWL 40                /* km/h; a driver that is slower never waits */
#define HELD_SLIDE 2.0f         /* degrees of slide that a turn needs */
#define CATCH_SLIDE 2.0f        /* degrees of steering for each degree beyond it */
#define FAST_HANDS 2            /* times the original steering rate */

static inline s32 has_own_pace(void) { return lambo_rival_option(RIVAL_PACE_MODE) != RIVAL_PACE_ORIGINAL; }

static inline s32 between(f64 value, f64 low, f64 high) { return value > low && value < high; }

static inline f32 length(f32 x, f32 z) { return square_root((x * x) + (z * z)); }

/* The waypoint after or before from_waypoint, across the end of the route. */
static inline s16 waypoint_after(void) {
    const s16 next = (s16)(from_waypoint + 1);
    return routes[route_index].last < next ? routes[routes[route_index].next].first : next;
}
static inline s16 waypoint_before(void) {
    const s16 previous = (s16)(from_waypoint - 1);
    return previous < routes[route_index].first ? routes[routes[route_index].previous].last : previous;
}

static inline void enter_next_route(void) {
    from_waypoint = (s16)(((from_waypoint - routes[route_index].last) + routes[routes[route_index].next].first) - 1);
    route_index = routes[route_index].next;
}
static inline void enter_previous_route(void) {
    from_waypoint = (s16)((from_waypoint - routes[route_index].first) + routes[routes[route_index].previous].last + 1);
    route_index = routes[route_index].previous;
}

static inline void limit_angle(void) {
    if ((f64)angle > 15.0) angle = 15.0f;
    if ((f64)angle < -15.0) angle = -15.0f;
}

/* Record the direction of the track at five waypoints ahead, and how far each
 * one turns away from the first. */
static inline void look_ahead(void) {
    route_index = SELF->route;
    from_waypoint = SELF->waypoint;
    counter = 0;
    do {
        path[counter].waypoint = from_waypoint;
        to_waypoint = waypoint_after();
        reverse_waypoint = waypoint_before();
        delta_x = waypoints[to_waypoint].x - waypoints[reverse_waypoint].x;
        delta_z = waypoints[to_waypoint].z - waypoints[reverse_waypoint].z;
        work = 1.0f / length(delta_x, delta_z);
        delta_x = delta_x * work;
        path[counter].direction_x = delta_x;
        delta_z = delta_z * work;
        path[counter].direction_z = delta_z;
        if (counter != 0) {
            cosine = (delta_x * wall_x) + (delta_z * wall_z);
            sine = (delta_x * wall_z) - (delta_z * wall_x);
            angle = direction_degrees(cosine, sine);
            if (HALF_TURN_DEGREES < (f64)angle) angle = (f32)((f64)angle - FULL_TURN_DEGREES);
            path[counter].turn = angle;
            angle = angle / (f32)(1 << (counter - 1));
            path[counter].turn_share = angle;
        } else {
            path[counter].turn_share = 0.0f;
            path[counter].turn = 0.0f;
            wall_x = delta_x;
            wall_z = delta_z;
        }
        if (race_reversed == 0) {
            from_waypoint = (s16)(from_waypoint + look_ahead_step[counter]);
            while (routes[route_index].last < from_waypoint) enter_next_route();
        } else {
            from_waypoint = (s16)(from_waypoint - look_ahead_step[counter]);
            while (from_waypoint < routes[route_index].first) enter_previous_route();
        }
        ++counter;
    } while (counter < LOOK_AHEAD);
}

/* The place across the track to aim for, -1 to 1 before it is scaled by the
 * width: the inside of the turns ahead plus a slow wander. */
static inline f32 choose_lane(void) {
    f32 lane = 0.0f;
    f32 wander;
    s32 step;
    for (step = 1; step < LOOK_AHEAD; ++step) {
        angle = path[step].turn_share - path[step - 1].turn_share;
        limit_angle();
        lane += angle * turn_weight(step - 1, race_difficulty);
    }
    lane *= circuit_lane_scale[race_circuit];
    if (lane_limit(race_difficulty, race_circuit) < lane) lane = lane_limit(race_difficulty, race_circuit);
    if (lane < -lane_limit(race_difficulty, race_circuit)) lane = -lane_limit(race_difficulty, race_circuit);

    SELF->wander_ticks += 1;
    if (SELF->wander_ticks >= 601) {
        SELF->wander_ticks = 0;
        SELF->wander_step += 1;
        if (SELF->wander_step >= 16) SELF->wander_step = 0;
    }
    work = path[2].turn + path[1].turn;
    wander = lane_wander[SELF->wander_step];
    if (between(work, -2.5, 2.5)) lane += wander * (race_difficulty == 0 ? 10.0f : 5.0f);
    else lane += race_difficulty == 0 ? wander * 5.0f : wander;

    /* Stay outside before a sharp turn that has not started. */
    angle = path[2].turn;
    if (SHARP_RIGHT < (f64)path[4].turn && between(angle, -6.0, 6.0))
        lane = -lane_limit(race_difficulty, race_circuit);
    if ((f64)path[4].turn < SHARP_LEFT && between(angle, -6.0, 6.0))
        lane = lane_limit(race_difficulty, race_circuit);
    SELF->chosen_lane = (s16)(s32)lane;
    return lane;
}

/* Room beside this car: the nearest cars level with it on either side. */
static inline void measure_room(f32 *left, f32 *right) {
    *left = -40.0f;
    *right = 40.0f;
    route_index = SELF->route;
    from_waypoint = SELF->waypoint;
    to_waypoint = waypoint_after();
    reverse_waypoint = waypoint_before();
    delta_x = waypoints[from_waypoint].x - waypoints[reverse_waypoint].x;
    delta_z = waypoints[from_waypoint].z - waypoints[reverse_waypoint].z;
    work_b = length(delta_x, delta_z);
    delta_x = waypoints[to_waypoint].x - waypoints[from_waypoint].x;
    delta_z = waypoints[to_waypoint].z - waypoints[from_waypoint].z;
    work = length(delta_x, delta_z) + work_b;
    angle = SELF->along + work_b;
    for (counter = 1; field_size >= counter; ++counter) {
        third_index = racers[counter].waypoint;
        if (counter == now_channel) continue;
        if (third_index != reverse_waypoint && third_index != from_waypoint && third_index != to_waypoint) continue;
        if (third_index == reverse_waypoint) reach = racers[counter].along - angle;
        if (third_index == from_waypoint) reach = (racers[counter].along + work_b) - angle;
        if (third_index == to_waypoint) reach = (racers[counter].along + work) - angle;
        if ((f64)reach >= -5.0 && (f64)reach <= 5.0) {
            reach = SELF->across - racers[counter].across;
            if (reach >= 0.0f) {
                if (reach < *right) *right = reach;
            } else if (*left < reach) {
                *left = reach;
            }
        }
    }
}

static inline void choose_player_pan(void) {
    if (player_count == 1) scratch = CENTER_PAN;
    else if (viewport_port == 1) scratch = 0;
    else scratch = 0x80;
}

/* The sound of this car passing a player's car, viewport_port. */
static inline void play_passing_sound(void) {
    Racer *const player = &racers[viewport_port];
    if (race_mode == MODE_DEMO || player_count >= 3) return;
    if (SELF->waypoint != from_waypoint && player->status == RACER_RUNNING &&
        vehicles[vehicle_of_channel[viewport_port]].channel < FIRST_COMPUTER_CHANNEL) {
        choose_player_pan();
        if ((f64)work > 0.25 && (f64)work < 6.0) {
            player->pass_sound_delay -= 1;
            if (player->pass_sound_delay < 0) {
                player->pass_sound_delay = PASS_SOUND_DELAY;
                play_sound(SOUND_PASSED_CLOSE, 0.93f, FULL_PITCH, scratch, 0);
            }
        } else if ((f64)work < 10.0 || ((f64)reach > 4.0 && (f64)reach < 20.0)) {
            player->pass_sound_delay -= 1;
            if (player->pass_sound_delay < 0) {
                player->pass_sound_delay = PASS_SOUND_DELAY;
                play_sound(SOUND_PASSED, 0.5f, FULL_PITCH, scratch, 0);
            }
        }
        return;
    }
    if (vehicles[vehicle_of_channel[viewport_port]].channel < FIRST_COMPUTER_CHANNEL && work > 520.0f &&
        PASS_NEAREST < reach && reach < PASS_FARTHEST && SELF->waypoint != from_waypoint) {
        player->pass_sound_delay -= 30;
        if (player->pass_sound_delay < 10) {
            choose_player_pan();
            player->pass_sound_delay = PASS_SOUND_DELAY;
            play_sound(SOUND_PASSED_FAST, 0.5f, FULL_PITCH, scratch, 0);
        }
    }
}

/* Whether viewport_port is another car at from_waypoint that this one gains on.
 * Leaves the difference of their velocities in along_x and along_z. */
static inline s32 gains_on_car(void) {
    if (viewport_port == now_channel || racers[viewport_port].waypoint != from_waypoint) return 0;
    scratch_vehicle = vehicle_of_channel[viewport_port];
    along_x = tangent_x - vehicles[scratch_vehicle].velocity_x;
    along_z = tangent_z - vehicles[scratch_vehicle].velocity_z;
    return ((along_x * tangent_x) + (along_z * tangent_z)) >= 0.0f;
}

/* Whether a third car is in the way at this place beside the car to pass. */
static inline s32 is_taken(f32 place) {
    s32 channel;
    for (channel = 1; channel <= field_size; ++channel) {
        const Racer *const other = &racers[channel];
        const f32 apart = other->across - place;
        if (channel == now_channel || channel == viewport_port || other->route != racers[viewport_port].route) continue;
        if (other->waypoint < racers[viewport_port].waypoint - 1 || other->waypoint > racers[viewport_port].waypoint + 1) continue;
        if (apart > -CAR_ROOM && apart < CAR_ROOM) return 1;
    }
    return 0;
}

/* Two cars side by side each have the other one within reach. Neither may wait then, and
 * a queue that stands must start again. */
static inline s32 must_wait(void) {
    return reach < FOLLOW_DISTANCE && CAR->speed > CRAWL &&
           local_x * CAR->facing_x + local_z * CAR->facing_z > CAR_ROOM;
}

/* A car's side stays the same while it is free. Without a free side the car
 * follows, and the answer is 1 when it is too close for that. */
static inline s32 pass_with_care(f32 *lane, s16 *ahead) {
    const f32 other = racers[viewport_port].across;
    const s32 right_is_free = along_x < half_width - other && !is_taken(other + along_x);
    const s32 left_is_free = along_x < other + half_width && !is_taken(other - along_x);
    if (!right_is_free && !left_is_free) return must_wait();
    *lane = (right_is_free && (!left_is_free || angle < 0.0f) ? other + along_x : other - along_x) / half_width;
    *ahead = steer_ahead(race_difficulty, race_circuit);
    return 0;
}

/* Aim beside the car ahead when it is in the way. The answer is 1 when this car
 * must wait behind it. */
static inline s32 pass_car(f32 left, f32 right, f32 *lane, s16 *ahead) {
    work = length(along_x, along_z);
    if ((f64)work == 0.0) work = SMALLEST_SPEED;
    local_x = (f32)((f64)(vehicles[scratch_vehicle].position_x - CAR->position_x) * PASS_X_SCALE);
    local_z = (f32)((f64)(vehicles[scratch_vehicle].position_z - CAR->position_z) * PASS_Z_SCALE);
    reach = length(local_x, local_z);
    work_b = racers[viewport_port].across - *lane;
    angle = racers[viewport_port].across - SELF->across;
    if (!((f64)reach < 7.0)) {
        work = (reach * reach) / work;
        if (!((f64)work < PASS_TIME)) return 0;
        if (!(work_b < 4.0f && work_b > -4.0f) && !(angle < 4.0f && angle > -4.0f)) return 0;
    }
    along_x = 4.0f / circuit_lane_scale[race_circuit];
    half_width = (f32)((f64)waypoints[from_waypoint].width * 0.5);
    if (has_own_pace()) return pass_with_care(lane, ahead);
    {
        const f32 other = racers[viewport_port].across;
        const s32 passes_right = work_b >= 0.0f
            ? along_x < half_width - other && (f64)left < (f64)angle * 1.25
            : !(along_x < other + half_width && (f64)right < (f64)angle * 1.25);
        *lane = (passes_right ? other + along_x : other - along_x) / half_width;
    }
    *ahead = steer_ahead(race_difficulty, race_circuit);
    if (racers[viewport_port].pit_view == 0) racers[viewport_port].mistake_delay -= 1;
    SELF->mistake_delay += 2;
    return 0;
}

static inline s32 watched_waypoints(void) { return (CAR->speed >> 4) + 6; }

/* Look along the route for a car to pass, farther at speed. */
static inline s32 look_for_cars(f32 left, f32 right, f32 *lane, s16 *ahead) {
    s32 waits = 0, is_found = 0;
    tangent_x = CAR->velocity_x;
    tangent_z = CAR->velocity_z;
    /* The original ended the search with the count alone, which is not enough for a car
     * that lands on the road from far above with a speed of thousands. */
    for (counter = 0; counter < watched_waypoints() && !is_found; ++counter) {
        for (viewport_port = 1; field_size >= viewport_port; ++viewport_port) {
            if (!gains_on_car()) continue;
            waits = pass_car(left, right, lane, ahead);
            play_passing_sound();
            counter = 100;
            is_found = 1;
            break;
        }
        from_waypoint = race_reversed == 0 ? waypoint_after() : waypoint_before();
    }
    return waits;
}

/* Keep from_waypoint in to_waypoint when it is the nearest so far. */
static inline void keep_nearest(void) {
    local_x = near_x - waypoints[from_waypoint].x;
    local_z = near_z - waypoints[from_waypoint].z;
    work = length(local_x, local_z);
    if (work < work_b) {
        work_b = work;
        to_waypoint = from_waypoint;
    }
}

/* Take up the pit route when a car near its end is off its own route. */
static inline void join_route(s16 *ahead, s16 *rejoined) {
    from_waypoint = to_waypoint;
    *ahead = 0;
    route_index = fourth_index;
    *rejoined += 1;
    CAR->throttle_demand = 50;
}

static inline void find_route(s16 *ahead, s16 *rejoined) {
    near_x = (f32)((f64)CAR->position_x * TRACK_X_SCALE);
    near_z = (f32)((f64)CAR->position_z * TRACK_Z_SCALE);
    route_index = SELF->route;
    from_waypoint = SELF->waypoint;
    delta_x = waypoints[from_waypoint].x - near_x;
    delta_z = waypoints[from_waypoint].z - near_z;
    *rejoined = 0;
    reach = length(delta_x, delta_z);
    if (!((f32)(waypoints[from_waypoint].width + 10) < reach)) return;

    fourth_index = routes[route_index].pit_forward;
    if (fourth_index >= 0 && from_waypoint - routes[route_index].first < 30) {
        work_b = reach;
        to_waypoint = -1;
        if (routes[fourth_index].last < routes[fourth_index].first + 30) scratch = routes[fourth_index].last;
        else scratch = (s16)(routes[fourth_index].first + 30);
        for (from_waypoint = routes[fourth_index].first; from_waypoint < scratch; ++from_waypoint) keep_nearest();
        if (to_waypoint < 0) {
            from_waypoint = SELF->waypoint;
        } else {
            to_waypoint -= 2;
            if (to_waypoint < routes[fourth_index].first) to_waypoint = routes[fourth_index].first;
            join_route(ahead, rejoined);
        }
        return;
    }
    fourth_index = routes[route_index].pit_reverse;
    if (fourth_index >= 0 && routes[route_index].last - from_waypoint < 30) {
        work_b = reach;
        to_waypoint = -1;
        if (routes[fourth_index].last - 30 < routes[fourth_index].first) scratch = routes[fourth_index].first;
        else scratch = (s16)(routes[fourth_index].last - 30);
        for (from_waypoint = routes[fourth_index].last; scratch < from_waypoint; --from_waypoint) keep_nearest();
        if (to_waypoint < 0) {
            from_waypoint = SELF->waypoint;
        } else {
            to_waypoint += 2;
            if (routes[fourth_index].last < to_waypoint) to_waypoint = routes[fourth_index].last;
            join_route(ahead, rejoined);
        }
    }
}

static inline void normalize_delta(void) {
    work = 1.0f / length(delta_x, delta_z);
    delta_x = delta_x * work;
    delta_z = delta_z * work;
}

/* Leave the direction from the car to its aim point in delta_x and delta_z. */
static inline void aim_ahead(f32 lane, f32 left, f32 right, s16 ahead) {
    if (race_reversed == 0) {
        from_waypoint = (s16)(from_waypoint + ahead);
        if (routes[route_index].last < from_waypoint) enter_next_route();
    } else {
        from_waypoint = (s16)(from_waypoint - ahead);
        if (from_waypoint < routes[route_index].first) enter_previous_route();
    }
    to_waypoint = waypoint_after();
    reverse_waypoint = waypoint_before();
    delta_x = waypoints[to_waypoint].x - waypoints[reverse_waypoint].x;
    delta_z = waypoints[to_waypoint].z - waypoints[reverse_waypoint].z;
    normalize_delta();
    lane = (f32)((f64)lane * ((f64)waypoints[from_waypoint].width * 0.5));
    reach = SELF->across - lane;
    if ((f64)right < 6.0 && (f64)right * 0.25 < (f64)reach) lane = (f32)((f64)lane + ((f64)reach + 4.0));
    if ((f64)left > -6.0 && (f64)reach < (f64)left * 0.25) lane = (f32)((f64)lane + ((f64)reach - 4.0));
    reach = aim_lead(race_difficulty, race_circuit) + SELF->along;
    if (race_reversed == 0) {
        local_x = (waypoints[from_waypoint].x + (delta_z * lane)) + (delta_x * reach);
        local_z = (waypoints[from_waypoint].z - (delta_x * lane)) + (delta_z * reach);
    } else {
        local_x = (waypoints[from_waypoint].x + (delta_z * lane)) - (delta_x * reach);
        local_z = (waypoints[from_waypoint].z - (delta_x * lane)) - (delta_z * reach);
    }
    delta_x = local_x - near_x;
    delta_z = local_z - near_z;
    normalize_delta();
}

/* mistake_delay runs down until the car makes a mistake, which then lasts mistake_ticks
 * updates: the car aims to one side and does not brake for turns. */
static inline void begin_mistake(void) {
    if (SELF->mistake_ticks != 0) return;
    SELF->mistake_ticks = (s16)lambo_ai_mistake_ticks(mistake_length[race_difficulty]);
    SELF->mistake_delay = (s16)((SELF->rank * 16) + mistake_interval[race_difficulty]);
}

static inline void aim_aside(void) {
    begin_mistake();
    angle = (f32)((f64)lane_wander[SELF->wander_step] * MISTAKE_ANGLE);
    sine = sine_of(angle);
    cosine = cosine_of(angle);
    wall_x = delta_x;
    wall_z = delta_z;
    delta_z = (delta_z * cosine) + (delta_x * sine);
    delta_x = (delta_x * cosine) - (delta_z * sine);
}

static inline void ease_throttle(void) {
    CAR->throttle_demand -= 10;
    if (CAR->throttle_demand < 0) CAR->throttle_demand = 0;
}

static inline void press_throttle(void) {
    CAR->throttle_demand += 10;
    if (SELF->pace_whole < CAR->throttle_demand) CAR->throttle_demand = SELF->pace_whole;
}

/* A finished computer car only rolls on. */
static inline void press_race_throttle(void) {
    if (SELF->status != RACER_FINISHED || CAR->channel < FIRST_COMPUTER_CHANNEL) {
        press_throttle();
    } else {
        CAR->throttle_demand += 10;
        if (CAR->throttle_demand >= 51) CAR->throttle_demand = 50;
    }
}

/* Slow down, then turn on the spot until the aim point is in front. */
static inline void turn_around(void) {
    if (CAR->speed >= 81) {
        ease_throttle();
        show_pressed_brake_part();
        CAR->brake_demand = 8.0f;
    } else {
        show_released_brake_part();
        if (CAR->speed < 60) {
            CAR->throttle_demand += 10;
            {
                const s16 throttle = CAR->throttle_demand;
                u32 cap = lambo_ai_maneuver_cap_query();
                if (!((s64)throttle < (s64)(cap + 1u)))
                    CAR->throttle_demand = (s16) lambo_ai_maneuver_cap_query();
            }
        } else {
            ease_throttle();
        }
    }
    steering_work = ((CAR->facing_x * path[0].direction_z) - (path[0].direction_x * CAR->facing_z)) < 0.0f ? -50 : 50;
    if (race_reversed != 0) steering_work = (s16)-steering_work;
}

/* Which way and how far the car moves to one side of where it points, in degrees. */
static inline f32 slide_angle(void) {
    const f32 pace = length(CAR->velocity_x, CAR->velocity_z);
    if (CAR->speed <= 60 || pace <= 0.0f) return 0.0f;
    return (CAR->velocity_z * CAR->facing_x - CAR->velocity_x * CAR->facing_z) / pace * 57.3f;
}

/* Steer into a slide before it becomes a spin. */
static inline void catch_slide(void) {
    const f32 slide = slide_angle();
    const f32 beyond = slide > HELD_SLIDE ? slide - HELD_SLIDE : slide < -HELD_SLIDE ? slide + HELD_SLIDE : 0.0f;
    steering_work = (s16)(steering_work + (s32)(beyond * CATCH_SLIDE));
    if (steering_work > 35) steering_work = 35;
    if (steering_work < -35) steering_work = -35;
}

static inline void steer(s32 hands) {
    const s16 step = (s16)(steering_rate[race_difficulty] * hands);
    scratch = (s16)(steering_work - CAR->steering_demand);
    if (step < scratch) steering_work = (s16)(step + CAR->steering_demand);
    if (scratch < -step) steering_work = (s16)(CAR->steering_demand - step);
    CAR->steering_demand = steering_work;
}

static inline void drive_into_pit(void) {
    if (CAR->speed >= 201) {
        show_pressed_brake_part();
        CAR->brake_demand = 12.0f;
        return;
    }
    show_released_brake_part();
    if (CAR->speed >= 101) ease_throttle();
    else press_throttle();
}

/* Brake or accelerate for the turn between the last two points of the path. */
static inline void drive_route(void) {
    angle = (f32)((f64)(path[4].turn + path[3].turn) * 0.5);
    work = (f32)((f64)SELF->across / ((f64)waypoints[path[0].waypoint].width * 0.5));
    if ((f64)angle < 0.0) {
        angle = -angle;
        if ((f64)work < -0.5) angle = (f32)((f64)angle * (1.0 - ((f64)work * INSIDE_LEFT)));
    } else if ((f64)work > 0.5) {
        angle = (f32)((f64)angle * (1.0 + ((f64)work * INSIDE_RIGHT)));
    }
    angle = angle - 65.0f;
    if (!((f64)angle > 0.0)) {
        show_released_brake_part();
        press_race_throttle();
        return;
    }
    work = (f32)((f64)lambo_ai_turn_speed(turn_speed[race_difficulty]) - ((f64)angle * 3.0));
    work = (f32)CAR->speed - work;
    if (BRAKE_ABOVE < (f64)work) {
        if (SELF->mistake_delay < 0 || SELF->mistake_ticks != 0) {
            begin_mistake();
            show_released_brake_part();
        } else {
            CAR->brake_demand = (f32)(((f64)work - 30.0) * BRAKE_SCALE);
            show_pressed_brake_part();
        }
        return;
    }
    show_released_brake_part();
    if (EASE_ABOVE < (f64)work) ease_throttle();
    else press_race_throttle();
}

__attribute__((section(".recomp_patch")))
void drive_computer_car(void) {
    f32 lane, left, right;
    s32 waits;
    const s32 own_pace = has_own_pace();
    s16 ahead;          /* waypoints between the car and its aim point */
    s16 rejoined;

    if (SELF->mistake_ticks != 0) SELF->mistake_ticks -= 1;
    SELF->mistake_delay -= mistake_step[race_difficulty];
    if (own_pace) SELF->mistake_delay += (s16)(lambo_rival_option(RIVAL_SKILL) * mistake_step[race_difficulty] / SKILL_MISTAKES);
    look_ahead();
    lane = choose_lane();
    ahead = steer_ahead(race_difficulty, race_circuit);
    second_index = (s16)(((CAR->speed + 0x20) >> 6) - 3);
    if (second_index > 0) ahead += second_index;
    measure_room(&left, &right);
    waits = look_for_cars(left, right, &lane, &ahead);

    wall_x = CAR->facing_x;
    wall_z = CAR->facing_z;
    find_route(&ahead, &rejoined);
    aim_ahead(lane, left, right, ahead);
    if (SELF->mistake_ticks != 0 || (SELF->mistake_delay < 0 && (f64)path[2].turn > 12.0)) aim_aside();

    cosine = (wall_x * delta_x) + (wall_z * delta_z);
    if (rejoined == 0 && cosine < 0.0f) {
        turn_around();
    } else {
        sine = (delta_z * wall_x) - (delta_x * wall_z);
        steering_work = (s16)(s32)((f32)steering_gain[race_difficulty] * sine);
        if (steering_work > 35) steering_work = 35;
        else if (steering_work < -35) steering_work = -35;
    }
    if (own_pace) catch_slide();
    steer(own_pace ? FAST_HANDS : 1);
    CAR->brake_latch &= BRAKE_LATCH_COUNT;
    CAR->clutch = 0;
    if (SELF->status == RACER_ENTERING_PIT) drive_into_pit();
    else drive_route();
    if (waits) ease_throttle(), ease_throttle();
}
