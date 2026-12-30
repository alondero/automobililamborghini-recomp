#include "host_presentation.h"
#include "physics_rate.h"
#include "race_world.h"

/* Recovered USA track wall collision, runtime 0x8005A084..0x8005DA60 (ROM
 * 0x5AC84..0x5E660). The movement body calls it on the game thread with one
 * vehicle index. It tests the car's four body corners against the walls of the
 * current track sector, pushes the car back inside, turns it along the wall,
 * and changes its velocity. A slow car stuck nose-first is backed away and
 * turned toward the next waypoint.
 * Evidence and contracts: docs/wall-collision-source.md. */

/* One corner that is outside the track. Offsets are from the car's center. */
typedef struct {
    f32 offset_x, offset_z;
    f32 wall_point_x, wall_point_z;
    f32 wall_along_x, wall_along_z;
    f32 unit_x, unit_z;     /* the offset, normalized */
} Contact;
_Static_assert(sizeof(Contact) == 0x20, "Contact stride");
#define contacts ((Contact *)0x80098610u)

#define FIRST_NOSE_CORNER 2
#define stuck_turn_degrees F32S(0x80089b40u)    /* by difficulty */

/* Scratch vectors, reused for several quantities in turn. */
#define corner block_index
#define lead row                /* contact the car moves toward */
#define other second_index        /* second contact */
#define arm_x frame_side_x
#define arm_z frame_side_z
#define saved_facing_z frame_side_y
#define base_x frame_up_x
#define base_z frame_up_z
#define course_x point_b_x
#define course_z point_b_z
#define old_arm_x frame_x
#define old_arm_z frame_z

/* Constants stay at their ROM addresses, one for each use. */
#define TURN_DEAD_POSITIVE F64_AT(0x8008e630u)  /* 0.00001 */
#define TURN_DEAD_NEGATIVE F64_AT(0x8008e638u)  /* -0.00001 */
#define HEARING_RANGE F32_AT(0x8008e640u)       /* 3000 */
#define IMPACT_PERCENT F64_AT(0x8008e648u)      /* 0.01 */
#define IMPACT_VOLUME F64_AT(0x8008e650u)       /* 30000 */
#define SCRAPE_SCALE F64_AT(0x8008e658u)        /* 1.2 */
#define BOUNCE_SCALE F64_AT(0x8008e660u)        /* 1.1 */
#define SPIN_SCALE F64_AT(0x8008e668u)          /* 0.0075 */
#define SPIN_DEAD_NEGATIVE F64_AT(0x8008e670u)  /* -0.0001 */
#define SPIN_DEAD_POSITIVE F64_AT(0x8008e678u)  /* 0.0001 */
#define HEAD_ON F64_AT(0x8008e680u)             /* 0.9848, cosine of 10 degrees */
/* A contact takes the speed into the wall away, so both stuck speeds are compared
 * with what a pushing car gained since the last contact. A step gains less. */
#define STUCK_SPEED F64_AT(0x8008e688u)         /* 0.2 */
#define CORNER_RADIANS 0x8008e690u              /* pi / 180 */
#define FLAT_HEARING_RANGE F32_AT(0x8008e698u)  /* 3000 */
#define FLAT_IMPACT_VOLUME F32_AT(0x8008e69cu)  /* 18000 */
#define ALREADY_FLAT F64_AT(0x8008e6a0u)        /* 0.99999 */
#define FLAT_STUCK_SPEED F64_AT(0x8008e6a8u)    /* 0.2 */
#define FLAT_RADIANS 0x8008e6b0u                /* pi / 180 */
#define FLAT_FRICTION F64_AT(0x8008e6b8u)       /* 0.01 */
#define FLAT_FRICTION_LIMIT F64_AT(0x8008e6c0u) /* 0.3 */
#define FLAT_FRICTION_MAX F32_AT(0x8008e6c8u)   /* 0.3 */
#define FLAT_BOUNCE F64_AT(0x8008e6d0u)         /* 1.03 */

#define SOUND_IMPACT 12
#define HALF_WIDTH 135.0f       /* closest the car's center gets to a wall */

static f32 length_squared(f32 x, f32 z) {
    return x * x + z * z;
}

static void find_contacts(s16 car, Vehicle *vehicle, const Racer *racer, s16 *nose_hits) {
    row = (s16)vehicle->category;
    hits = 0;
    corner = 3;
    do {
        local_x = car_shapes[row].corners_x[corner];
        local_y = 0.0f;
        local_z = car_shapes[row].corners_z[corner];
        turn_point_with_car(car);
        arm_x = local_x;
        contacts[hits].offset_x = local_x;
        arm_z = local_z;
        contacts[hits].offset_z = local_z;
        local_x = local_x + vehicle->position_x;
        local_z = local_z + vehicle->position_z;
        if (find_wall(racer->sector) != 0) {
            Contact *contact = &contacts[hits];
            contact->wall_point_x = wall_x;
            contact->wall_point_z = wall_z;
            contact->wall_along_x = along_x;
            contact->wall_along_z = along_z;
            work = 1.0f / square_root(length_squared(arm_x, arm_z));
            contact->unit_x = arm_x * work;
            contact->unit_z = arm_z * work;
            hits += 1;
            if (corner >= FIRST_NOSE_CORNER) *nose_hits += 1;
        }
        corner -= 1;
    } while (corner >= 0);
}

/* Sine of the angle from the camera's view direction to the car. */
static void find_pan(void) {
    if (reach != 0.0f) {
        sine = (delta_z * camera_forward_x[now_channel] - camera_forward_z[now_channel] * delta_x) / reach;
    } else {
        sine = 0.0f;
    }
}

static void sound_impact(Racer *racer) {
    play_sound(SOUND_IMPACT, 0.5f, scratch, to_unsigned(64.0f * sine + 64.0f), 0);
    racer->impact_delay = 10;
}

/* The controller port of a racing player's car goes to `counter`. */
static s32 has_controller(const Racer *racer) {
    if (racer->status == RACER_FINISHED) return 0;
    counter = (s16)(vehicles[vehicle_of_channel[now_channel]].channel - 1);
    return counter < 4;
}

static void rumble_from_scratch(void) {
    if (scratch < 2 || race_mode == MODE_DEMO) return;
    scratch -= 20;
    if (scratch < 30) scratch = 30;
    if (rumble_intensity(counter) < scratch) rumble_intensity(counter) = scratch;
    rumble_ticks(counter) = 10;
}

/* Computer cars ease off the steering while they touch a wall. */
static void relax_steering(Vehicle *vehicle) {
    if (vehicle->channel >= FIRST_COMPUTER_CHANNEL && is_last_step()) vehicle->steering_demand >>= 1;
}

/* Back away from the wall and turn toward the next waypoint. */
static void turn_to_track(Vehicle *vehicle, const Racer *racer, u32 radians) {
    part_index = racer->route;
    from_waypoint = racer->waypoint;
    if (race_reversed == 0) {
        to_waypoint = (s16)(from_waypoint + 1);
        if (routes[part_index].last < to_waypoint) to_waypoint = routes[routes[part_index].next].first;
    } else {
        to_waypoint = (s16)(from_waypoint - 1);
        if (to_waypoint < routes[part_index].first) to_waypoint = routes[routes[part_index].previous].last;
    }
    tangent_x = waypoints[to_waypoint].x - waypoints[from_waypoint].x;
    tangent_z = waypoints[to_waypoint].z - waypoints[from_waypoint].z;
    arm_x = vehicle->facing_x;
    arm_z = vehicle->facing_z;
    vehicle->position_x = vehicle->position_x - arm_x * 150.0f;
    vehicle->position_z = vehicle->position_z - arm_z * 150.0f;
    vehicle->velocity_x = vehicle->velocity_x - arm_x * 5.0f;
    vehicle->velocity_z = vehicle->velocity_z - arm_z * 5.0f;
    scratch_word = (surface_grip[vehicle->wheel_surface[3]] + surface_grip[vehicle->wheel_surface[0]] +
                    surface_grip[vehicle->wheel_surface[1]] + surface_grip[vehicle->wheel_surface[2]]) >> 2;
    angle = (f32)((f64)stuck_turn_degrees[race_difficulty] * F64_AT(radians) *
                  (f64)((f32)scratch_word / 1024.0f));
    scratch = (s16)(vehicle->channel - 1);
    if (scratch < 4 && control_scheme(scratch) == SCHEME_WHEEL) angle = (f32)((f64)angle * 0.5);
    sine = sine_of(angle);
    cosine = cosine_of(angle);
    if (0.0f <= arm_x * tangent_z - arm_z * tangent_x) {
        vehicle->yaw_sin = sine;
        vehicle->steering_demand = 40;
    } else {
        vehicle->yaw_sin = -sine;
        vehicle->steering_demand = -40;
    }
    vehicle->yaw_cos = cosine;
}

/* Move the car's center off the wall, then swing the touching corner back to
 * the wall about that center. */
static void align_corner(Vehicle *vehicle) {
    wall_x = contacts[0].wall_point_x;
    wall_z = contacts[0].wall_point_z;
    along_x = contacts[0].wall_along_x;
    along_z = contacts[0].wall_along_z;
    arm_x = contacts[0].offset_x;
    arm_z = contacts[0].offset_z;
    local_x = vehicle->position_x - wall_x;
    local_z = vehicle->position_z - wall_z;
    work = local_x * along_z - local_z * along_x;
    if (work < HALF_WIDTH) {
        work = HALF_WIDTH - work;
        vehicle->position_x = vehicle->position_x + along_z * work;
        vehicle->position_z = vehicle->position_z + -along_x * work;
        contacts[0].offset_x = contacts[0].offset_x - along_z * work;
        contacts[0].offset_z = contacts[0].offset_z - -along_x * work;
        work = HALF_WIDTH;
    }
    local_x = -along_z * work;
    local_z = along_x * work;
    angle = length_squared(arm_x, arm_z);
    work = square_root(angle - work * work);
    if (0.0f <= along_x * arm_x + along_z * arm_z) {
        local_x = local_x + work * along_x;
        local_z = local_z + work * along_z;
    } else {
        local_x = local_x - work * along_x;
        local_z = local_z - work * along_z;
    }
    work = 1.0f / square_root(length_squared(local_x, local_z));
    local_x = local_x * work;
    local_z = local_z * work;
    angle = square_root(angle);
    sine = (local_z * arm_x - local_x * arm_z) / angle;
    if (TURN_DEAD_POSITIVE < (f64)sine || (f64)sine < TURN_DEAD_NEGATIVE) {
        cosine = square_root(1.0f - sine * sine);
        base_x = vehicle->facing_x;
        frame_up_y = vehicle->facing_z;
        vehicle->facing_z = frame_up_y * cosine + base_x * sine;
        vehicle->facing_x = base_x * cosine - frame_up_y * sine;
    }
}

static void feel_corner_impact(const Vehicle *vehicle, Racer *racer) {
    delta_x = vehicle->position_x - camera_x[now_channel];
    delta_z = vehicle->position_z - camera_z[now_channel];
    reach = square_root(length_squared(delta_x, delta_z));
    if (racer->impact_delay != 0 || !(reach < HEARING_RANGE)) return;
    find_pan();
    if (angle < 0.0f) work = angle < -100.0f ? 100.0f : -angle;
    else work = 100.0f < angle ? 100.0f : angle;
    if (has_controller(racer)) {
        scratch = (s16)(s32)work;
        rumble_from_scratch();
    }
    work = (f32)((f64)work * IMPACT_PERCENT * IMPACT_VOLUME);
    scratch = (s16)(s32)(work - (reach - 1000.0f) * 6.0f);
    if (scratch > 8000) sound_impact(racer);
}

/* Reflect the velocity into the wall and slow the velocity along it. */
static void bounce_off_corner(Vehicle *vehicle) {
    work = (f32)((f64)angle * SCRAPE_SCALE);
    if (4.0 < (f64)work || (f64)work < -4.0) {
        if (0.0f <= work_b) {
            arm_x = (f32)((f64)arm_x - (f64)along_x * 4.0);
            arm_z = (f32)((f64)arm_z - (f64)along_z * 4.0);
        } else {
            arm_x = (f32)((f64)arm_x + (f64)along_x * 4.0);
            arm_z = (f32)((f64)arm_z + (f64)along_z * 4.0);
        }
    } else {
        if (work < 0.0f) work = -work;
        if (0.0f <= work_b) {
            arm_x = arm_x - along_x * work;
            arm_z = arm_z - along_z * work;
        } else {
            arm_x = arm_x + along_x * work;
            arm_z = arm_z + along_z * work;
        }
    }
    work = (f32)((f64)angle * BOUNCE_SCALE);
    base_x = along_z * work;
    base_z = -along_x * work;
    vehicle->velocity_x = arm_x - base_x;
    vehicle->velocity_z = arm_z - base_z;
}

/* Opt-in wall tuning: the car loses its speed into the wall and nothing else, and
 * the corner turns it half as far. */
static void glance_off_corner(Vehicle *vehicle) {
    const f32 into = angle < 0.0f ? angle : 0.0f;
    base_x = along_z * into;
    base_z = -along_x * into;
    vehicle->velocity_x = arm_x - base_x;
    vehicle->velocity_z = arm_z - base_z;
    base_x = base_x * 0.5f;
    base_z = base_z * 0.5f;
}

static void spin_from_corner(Vehicle *vehicle) {
    f32 arm_length;

    wall_x = contacts[0].offset_x;
    wall_z = contacts[0].offset_z;
    arm_length = square_root(length_squared(wall_x, wall_z));
    work = (base_x * wall_z - base_z * wall_x) / arm_length;
    if (47.0f < work) work = 47.0f;
    if (work < -47.0f) work = -47.0f;
    sine = (f32)((f64)work * SPIN_SCALE);
    if (SPIN_DEAD_NEGATIVE < (f64)sine && (f64)sine < SPIN_DEAD_POSITIVE) sine = 0.0f;
    vehicle->yaw_sin = sine;
    vehicle->yaw_cos = square_root(1.0f - sine * sine);
}

static void report_touch(const Vehicle *vehicle, s32 contact) {
    lambo_wall_touch(vehicle->channel, vehicle->position_x + contacts[contact].offset_x,
                     vehicle->position_z + contacts[contact].offset_z);
}

static void hit_corner(Vehicle *vehicle, Racer *racer) {
    relax_steering(vehicle);
    align_corner(vehicle);
    arm_x = vehicle->velocity_x;
    arm_z = vehicle->velocity_z;
    angle = arm_x * along_z - arm_z * along_x;      /* speed away from the wall */
    work_b = arm_x * along_x + arm_z * along_z;     /* speed along the wall */
    if (vehicle->channel < FIRST_COMPUTER_CHANNEL) lambo_physics_wall(1, angle, work_b);
    report_touch(vehicle, 0);
    feel_corner_impact(vehicle, racer);
    if (tuning_walls != 0) glance_off_corner(vehicle);
    else bounce_off_corner(vehicle);
    spin_from_corner(vehicle);

    /* Keep the corner on its side of the wall, then check for a stuck car. */
    arm_x = vehicle->position_x + wall_x - contacts[0].wall_point_x;
    arm_z = vehicle->position_z + wall_z - contacts[0].wall_point_z;
    work = arm_z * along_x - arm_x * along_z;
    if (work == 0.0f) return;
    arm_x = vehicle->facing_x;
    arm_z = vehicle->facing_z;
    if (0.0f < work) {
        vehicle->position_x = vehicle->position_x - along_z * -8.0f;
        vehicle->position_z = vehicle->position_z + along_x * -8.0f;
        cosine = arm_z * along_x - arm_x * along_z;
        work = vehicle->velocity_x * along_z - vehicle->velocity_z * along_x;
    } else {
        vehicle->position_x = vehicle->position_x - along_z * 8.0f;
        vehicle->position_z = vehicle->position_z + along_x * 8.0f;
        cosine = arm_x * along_z - arm_z * along_x;
        work = vehicle->velocity_z * along_x - vehicle->velocity_x * along_z;
    }
    if (HEAD_ON < (f64)cosine && for_step_f64(STUCK_SPEED) < (f64)work && work < 10.0f && vehicle->speed < 20) {
        turn_to_track(vehicle, racer, CORNER_RADIANS);
    }
}

static void hear_flat_impact(const Vehicle *vehicle, Racer *racer) {
    /* The original stores the Z distance over the X distance, so the range
     * and pan use Z twice removed: Z here and a stale delta_z. */
    delta_x = vehicle->position_x - camera_x[now_channel];
    delta_x = vehicle->position_z - camera_z[now_channel];
    reach = square_root(length_squared(delta_x, delta_z));
    if (racer->impact_delay != 0 || !(reach < FLAT_HEARING_RANGE)) return;
    find_pan();
    scratch = (s16)(s32)(FLAT_IMPACT_VOLUME - reach * 6.0f);
    sound_impact(racer);
}

/* `lead` is the contact nearest the direction of travel, and `other` the one
 * nearest that contact's wall normal. */
static void choose_contacts(const Vehicle *vehicle) {
    course_x = vehicle->velocity_x;
    course_z = vehicle->velocity_z;
    work = square_root(length_squared(course_x, course_z));
    if (work == 0.0f) {
        lead = 1;
        other = 0;
        return;
    }
    work = 1.0f / work;
    course_x = course_x * work;
    course_z = course_z * work;
    cosine = -2.0f;
    for (counter = 0; counter < hits; counter += 1) {
        along_x = contacts[counter].unit_x;
        along_z = contacts[counter].unit_z;
        sine = course_x * along_x + course_z * along_z;
        if (cosine < sine) {
            lead = counter;
            cosine = sine;
        }
    }
    cosine = -2.0f;
    course_x = -contacts[lead].wall_along_z;
    course_z = contacts[lead].wall_along_x;
    for (counter = 0; counter < hits; counter += 1) {
        if (counter == lead) continue;
        along_x = contacts[counter].unit_x;
        along_z = contacts[counter].unit_z;
        sine = along_x * course_x + along_z * course_z;
        if (cosine < sine) {
            other = counter;
            cosine = sine;
        }
    }
}

static void load_wall(s16 contact) {
    wall_x = contacts[contact].wall_point_x;
    wall_z = contacts[contact].wall_point_z;
    along_x = contacts[contact].wall_along_x;
    along_z = contacts[contact].wall_along_z;
}

/* Put `other` on its wall, then turn the car about it until `lead` touches
 * its wall too. */
static void align_side(Vehicle *vehicle) {
    base_x = vehicle->position_x;
    base_z = vehicle->position_z;
    load_wall(other);
    arm_x = contacts[other].offset_x;
    arm_z = contacts[other].offset_z;
    local_x = base_x + arm_x - wall_x;
    local_z = base_z + arm_z - wall_z;
    work = local_z * along_x - local_x * along_z;
    base_x = base_x - -along_z * work;
    base_z = base_z - along_x * work;
    vehicle->position_x = base_x;
    vehicle->position_z = base_z;

    arm_x = contacts[lead].offset_x;
    arm_z = contacts[lead].offset_z;
    arm_x = arm_x - contacts[other].offset_x;
    arm_z = arm_z - contacts[other].offset_z;
    angle = length_squared(arm_x, arm_z);
    load_wall(lead);
    local_x = contacts[other].offset_x + base_x - wall_x;
    local_z = contacts[other].offset_z + base_z - wall_z;
    work = local_z * along_x - local_x * along_z;
    local_x = along_z * work;
    local_z = -along_x * work;
    if (angle < work * work) {
        work = square_root(angle);
        along_x = contacts[other].wall_along_x;
        along_z = contacts[other].wall_along_z;
        local_z = 0.0f;
        local_x = 0.0f;
    } else {
        work = square_root(angle - work * work);
    }
    if (0.0f <= along_x * arm_x + along_z * arm_z) {
        local_x = local_x + work * along_x;
        local_z = local_z + work * along_z;
    } else {
        local_x = local_x - work * along_x;
        local_z = local_z - work * along_z;
    }
    cosine = (local_x * arm_x + local_z * arm_z) / angle;
    if (ALREADY_FLAT < (f64)cosine) {
        vehicle->yaw_cos = 1.0f;
        vehicle->yaw_sin = 0.0f;
        return;
    }
    sine = square_root(1.0f - cosine * cosine);
    if (local_z * arm_x - local_x * arm_z < 0.0f) sine = -sine;
    arm_x = vehicle->facing_x;
    saved_facing_z = vehicle->facing_z;
    vehicle->facing_z = saved_facing_z * cosine + arm_x * sine;
    vehicle->facing_x = arm_x * cosine - saved_facing_z * sine;
    old_arm_x = contacts[other].offset_x;
    old_arm_z = contacts[other].offset_z;
    arm_x = old_arm_x * cosine - old_arm_z * sine;
    arm_z = old_arm_z * cosine + old_arm_x * sine;
    vehicle->position_x = vehicle->position_x - (arm_x - old_arm_x);
    vehicle->position_z = vehicle->position_z - (arm_z - old_arm_z);
}

static void slide_along_wall(Vehicle *vehicle, const Racer *racer) {
    work = local_x * along_x + local_z * along_z;
    angle = local_z * along_x - local_x * along_z;
    if (local_y == 0.0f) return;
    local_y = 1.0f / local_y;
    local_x = local_x * local_y;
    local_z = local_z * local_y;
    base_x = (f32)((f64)angle * FLAT_FRICTION);
    if (FLAT_FRICTION_LIMIT < (f64)base_x) base_x = FLAT_FRICTION_MAX;
    if (tuning_walls != 0) base_x = base_x * 0.5f;
    base_x = base_x * work;
    arm_x = arm_x - along_x * base_x;
    arm_z = arm_z - along_z * base_x;
    work = tuning_walls != 0 ? angle : (f32)((f64)angle * FLAT_BOUNCE);
    arm_x = arm_x + along_z * work;
    arm_z = arm_z - along_x * work;
    vehicle->velocity_x = arm_x;
    vehicle->velocity_z = arm_z;
    vehicle->yaw_cos = 1.0f;
    vehicle->yaw_sin = 0.0f;
    if (work < 0.0f) scratch = (s16)(s32)-work;
    else scratch = (s16)(s32)work;
    if (scratch > 100) scratch = 100;
    if (has_controller(racer)) rumble_from_scratch();
}

static void hit_side(Vehicle *vehicle, Racer *racer, s32 nose_hits) {
    hear_flat_impact(vehicle, racer);
    relax_steering(vehicle);
    choose_contacts(vehicle);
    align_side(vehicle);
    along_x = contacts[lead].wall_along_x;
    along_z = contacts[lead].wall_along_z;
    local_x = arm_x = vehicle->velocity_x;
    local_z = arm_z = vehicle->velocity_z;
    local_y = local_z * along_x - local_x * along_z;
    if (vehicle->channel < FIRST_COMPUTER_CHANNEL)
        lambo_physics_wall(hits, -local_y, local_x * along_x + local_z * along_z);
    for (s32 contact = 0; contact < hits; ++contact) report_touch(vehicle, contact);
    if (nose_hits == 2 && local_y < 10.0f && for_step_f64(FLAT_STUCK_SPEED) < (f64)local_y && vehicle->speed < 20) {
        turn_to_track(vehicle, racer, FLAT_RADIANS);
    } else {
        slide_along_wall(vehicle, racer);
    }
}

__attribute__((section(".recomp_patch")))
void collide_with_walls(s32 vehicle_argument) {
    const s16 car = (s16)vehicle_argument;
    Vehicle *vehicle = &vehicles[car];
    Racer *racer = &racers[now_channel];
    s16 nose_hits = 0;

    if (racer->impact_delay != 0 && is_last_step()) racer->impact_delay -= 1;
    find_contacts(car, vehicle, racer, &nose_hits);
    if (hits == 0) return;
    if (hits == 1) hit_corner(vehicle, racer);
    else hit_side(vehicle, racer, nose_hits);
}
