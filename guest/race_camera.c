#include "race_world.h"
#include "camera_mount.h"
#include "native_ticks.h"

/* Recovered USA race cameras, runtime 0x80031850..0x80035C54 (ROM
 * 0x32450..0x36854). The frame builder calls it on the game thread once for
 * each view, with the channel, viewport and viewed vehicle in globals. It
 * writes the view matrix for the current graphics task and the angles that
 * place the sky. There are four cameras: the race intro, the pit view, the
 * chase camera and the cockpit camera.
 * Evidence and contracts: docs/race-camera-source.md. */

/* Lag between the car's course and the camera, as a sine and cosine pair. */
#define lag_sine F32S(0x800a2f40u)
#define lag_cosine F32S(0x800a2f68u)

/* Chase camera shape: eye height and the point it looks at, in car space. */
#define eye_height S16_AT(0x800a2dccu)
#define look_x F32_AT(0x800a2dc0u)
#define look_y F32_AT(0x800a2dc4u)
#define look_z F32_AT(0x800a2dc8u)
#define view_height S16S(0x8013e640u)
#define wanted_distance second_index
#define shown_distance row

/* Attract mode cuts between these shots. */
typedef struct {
    s16 ticks;
    s16 heading;
    u16 distance;
    s16 height;
    f32 look_offset_x, look_offset_y, look_offset_z;
} DemoShot;
_Static_assert(sizeof(DemoShot) == 0x14, "DemoShot stride");
#define demo_shots ((DemoShot *)0x80089740u)
#define DEMO_SHOTS 20

#define pit_box scratch_vehicle
#define ground_sector triangle_address          /* set by find_ground_height */

/* View matrix of the graphics task being built. */
/* The first three matrices of a task are the same for every view. */
#define FIRST_VIEW_MATRIX 3
#define view_matrix (task_matrices + (u32)(task_view * 64 + FIRST_VIEW_MATRIX * 64))

#define INTRO_DISTANCE 900.0f
#define PIT_SIDE_CLEARANCE 200.0f
#define CHASE_SIDE_CLEARANCE 190.0f
#define COCKPIT_SIGHT 1000.0f
#define ORBIT_REACH_MIN 100.0f
#define WATCH_GROUND_CLEARANCE 25.0f
#define COCKPIT_DISTANCE 101    /* shorter chase distances use the cockpit */

/* Constants stay at their ROM addresses, one for each use. */
#define INTRO_BEHIND F64_AT(0x8008de60u)        /* 0.01 */
#define INTRO_LAG_COSINE F32_AT(0x8008de68u)    /* cos 3 degrees */
#define INTRO_LAG_SINE F32_AT(0x8008de6cu)      /* -sin 3 degrees */
#define INTRO_SCALE(i) F64_AT(0x8008de70u + (i) * 8u)   /* 0.01 */
#define HALF_TURN F64_AT(0x8008dea0u)           /* pi */
#define PIT_RADIANS F64_AT(0x8008dea8u)         /* pi / 180 */
#define PIT_SCALES 0x8008deb0u                  /* six times 0.01 */
#define PIT_ROLL_RADIANS 0x8008dee0u            /* pi / 180 */
#define COURSE_GAIN F64_AT(0x8008dee8u)         /* 0.15 */
#define COURSE_DEAD_NEGATIVE F64_AT(0x8008def0u) /* -0.0001 */
#define COURSE_DEAD_POSITIVE F64_AT(0x8008def8u) /* 0.0001 */
#define LAG_LIMIT F64_AT(0x8008df00u)           /* 0.9975 */
#define LAG_LIMIT_COSINE F32_AT(0x8008df08u)    /* 0.9975 */
#define LAG_LIMIT_SINE F32_AT(0x8008df0cu)      /* 0.0697 */
#define LAG_LIMIT_NEGATIVE F32_AT(0x8008df10u)  /* -0.0697 */
#define CHASE_RADIANS F64_AT(0x8008df18u)       /* pi / 180 */
#define CLIMB_GAIN F64_AT(0x8008df20u)          /* -0.2 */
#define CHASE_SCALES 0x8008df28u                /* six times 0.01 */
#define CHASE_ROLL_RADIANS 0x8008df58u          /* pi / 180 */
#define COCKPIT_SCALES 0x8008df60u              /* six times 0.01 */
#define SCALE(base, i) F64_AT((base) + (i) * 8u)

/* Look-at view matrix: eye, target and up vector. */
void make_view_matrix(u32 matrix, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y, f32 at_z,
                   f32 up_x, f32 up_y, f32 up_z);

static f32 length_squared(f32 x, f32 z) {
    return x * x + z * z;
}

static f32 length_squared3(f32 x, f32 y, f32 z) {
    return x * x + y * y + z * z;
}

static f32 scaled(f32 value, f64 scale) {
    return (f32)((f64)value * scale);
}

/* The intro camera flies to the car, then behind it, and starts the
 * countdown when it arrives. */
static void approach_car(const Vehicle *vehicle) {
    const s16 c = now_channel;

    delta_x = camera_target_x[c] - vehicle->position_x;
    delta_y = camera_target_y[c] - (vehicle->position_y + 100.0f);
    delta_z = camera_target_z[c] - vehicle->position_z;
    work = square_root(length_squared3(delta_x, delta_y, delta_z));
    if (work <= 100.0f) {
        camera_target_x[c] = vehicle->position_x;
        camera_target_y[c] = vehicle->position_y + 100.0f;
        camera_target_z[c] = vehicle->position_z;
        if (vehicle->position_y + 200.0f < camera_y[c]) camera_y[c] = camera_y[c] - 5.0f;
    } else {
        work = 80.0f / work;
        camera_target_x[c] = camera_target_x[c] - delta_x * work;
        camera_target_y[c] = camera_target_y[c] - delta_y * work;
        camera_target_z[c] = camera_target_z[c] - delta_z * work;
    }
    delta_x = camera_x[c] - camera_target_x[c];
    delta_y = camera_y[c] - camera_target_y[c];
    delta_z = camera_z[c] - camera_target_z[c];
    work = square_root(length_squared3(delta_x, delta_y, delta_z));
    if (100.0f < work) {
        work = 80.0f / work;
        camera_x[c] = camera_x[c] - delta_x * work;
        camera_y[c] = camera_y[c] - delta_y * work;
        camera_z[c] = camera_z[c] - delta_z * work;
    }
}

static s32 is_target_on(const Vehicle *vehicle) {
    return vehicle->position_x == camera_target_x[now_channel] &&
           vehicle->position_y + 100.0f == camera_target_y[now_channel] &&
           vehicle->position_z == camera_target_z[now_channel];
}

/* Circle the car three degrees at a time until the camera is behind it. */
static void circle_car(const Vehicle *vehicle) {
    const s16 c = now_channel;

    work = -1.0f / work;
    delta_z = delta_z * work;
    if (INTRO_BEHIND < (f64)camera_course_z[c]) {
        delta_x = delta_x * work;
        cosine = INTRO_LAG_COSINE;
        lag_cosine[c] = cosine;
        sine = INTRO_LAG_SINE;
        lag_sine[c] = sine;
        camera_forward_x[c] = camera_course_x[c] = delta_x * cosine - delta_z * sine;
        camera_forward_z[c] = camera_course_z[c] = delta_z * cosine + delta_x * sine;
        camera_x[c] = camera_target_x[c] - camera_forward_x[c] * lambo_race_camera_distance(INTRO_DISTANCE);
        camera_z[c] = camera_target_z[c] - camera_forward_z[c] * lambo_race_camera_distance(INTRO_DISTANCE);
    } else {
        camera_distance[c] = 900;
        camera_ceiling[c] = (s16)(s32)((f32)view_height[camera_view[c]] + vehicle->position_y);
        camera_x[c] = camera_target_x[c] - lambo_race_camera_distance(INTRO_DISTANCE);
        camera_z[c] = camera_target_z[c];
        race_phase = PHASE_COUNTDOWN;
        play_sound(22, 0.5f, FULL_PITCH, CENTER_PAN, 0);
    }
    if (camera_y[c] < vehicle->position_y + 200.0f) camera_y[c] = vehicle->position_y + 200.0f;
}

static void run_intro_camera(const Vehicle *vehicle, const Racer *racer) {
    const s16 c = now_channel;

    camera_segments[c] = sectors[racer->sector].segment;
    camera_heading[c] = 0;
    approach_car(vehicle);
    delta_x = camera_x[c] - camera_target_x[c];
    delta_z = camera_z[c] - camera_target_z[c];
    work = square_root(length_squared(delta_x, delta_z));
    if (work < lambo_race_camera_distance(INTRO_DISTANCE)) {
        if (is_target_on(vehicle)) circle_car(vehicle);
    } else {
        work = -1.0f / work;
        camera_forward_x[c] = camera_course_x[c] = delta_x * work;
        camera_forward_z[c] = camera_course_z[c] = delta_z * work;
    }
    make_view_matrix(view_matrix, scaled(camera_x[c], INTRO_SCALE(0)), scaled(camera_y[c], INTRO_SCALE(1)),
                  scaled(camera_z[c], INTRO_SCALE(2)), scaled(camera_target_x[c], INTRO_SCALE(3)),
                  scaled(camera_target_y[c], INTRO_SCALE(4)), scaled(camera_target_z[c], INTRO_SCALE(5)),
                  0.0f, 1.0f, 0.0f);
    phase_timer = 0;
}

/* Keep one side of the camera inside the track walls. */
static s32 push_from_wall(const Racer *racer, f32 clearance) {
    const s16 c = now_channel;

    local_x = camera_x[c] + cosine * clearance;
    local_z = camera_z[c] - sine * clearance;
    if (find_wall(racer->last_sector) == 0) return 0;
    delta_x = camera_x[c] + cosine * clearance - wall_x;
    delta_z = camera_z[c] - sine * clearance - wall_z;
    work = delta_x * along_z - delta_z * along_x;
    delta_x = work * along_z;
    delta_z = -along_x * work;
    camera_x[c] = camera_x[c] - delta_x;
    camera_z[c] = camera_z[c] - delta_z;
    return 1;
}

static void scale_eye(u32 scales) {
    near_x = scaled(camera_x[now_channel], SCALE(scales, 3));
    near_y = scaled(camera_y[now_channel], SCALE(scales, 4));
    near_z = scaled(camera_z[now_channel], SCALE(scales, 5));
}

/* Unit horizontal view direction, with the eye in near_* and the target in
 * local_*. delta_y keeps the drop from the eye to the target. */
static void find_forward(void) {
    delta_x = local_x - near_x;
    delta_y = near_y - local_y;
    delta_z = local_z - near_z;
    work = 1.0f / square_root(length_squared(delta_x, delta_z));
    camera_forward_x[now_channel] = delta_x * work;
    camera_forward_z[now_channel] = delta_z * work;
}

static void find_sky_pitch(void) {
    work = square_root(length_squared3(delta_x, delta_y, delta_z));
    cosine = delta_y / work;
    sky_pitch = 256.0f * cosine;
}

/* Roll of the ground under the car across the view, from the ground normal in
 * tangent_x, cosine and tangent_z. */
static void find_roll(void) {
    sine = camera_forward_x[now_channel] * tangent_z + tangent_x * camera_forward_z[now_channel];
    work = 1.0f / square_root(length_squared(sine, cosine));
    sine = sine * work;
    cosine = cosine * work;
    sky_roll = direction_degrees(cosine, sine);
}

/* Aim the pit and chase cameras. The view leans half as far as the car, and by
 * `extra` degrees more. */
static void find_lean(const Vehicle *vehicle, u32 radians, f32 extra) {
    find_forward();
    find_sky_pitch();
    tangent_x = vehicle->ground_normal_neg_x;
    tangent_z = vehicle->ground_normal_z;
    cosine = vehicle->ground_normal_y;
    find_roll();
    if (180.0f <= sky_roll) sky_roll = (f32)((f64)sky_roll + (f64)(360.0f - sky_roll) * 0.5);
    else sky_roll = (f32)((f64)sky_roll * 0.5);
    if (extra != 0.0f) {
        sky_roll = sky_roll + extra;
        if (sky_roll < 0.0f) sky_roll = sky_roll + 360.0f;
        if (360.0f <= sky_roll) sky_roll = sky_roll - 360.0f;
    }
    angle = (f32)((f64)sky_roll * F64_AT(radians));
}

static void look_with_lean(void) {
    delta_x = sine_of(angle);
    delta_z = camera_forward_x[now_channel] * delta_x;
    delta_x = -camera_forward_z[now_channel] * delta_x;
    make_view_matrix(view_matrix, near_x, near_y, near_z, local_x, local_y, local_z, delta_x, delta_y, delta_z);
}

static void run_pit_camera(const Vehicle *vehicle, Racer *racer) {
    const s16 c = now_channel;
    const PitPlace *place;

    if (race_reversed == 0) pit_box = viewport;
    else pit_box = (s16)(2 - viewport);
    place = pit_place(race_circuit, pit_box);
    /* The third circuit's boxes face the other way. */
    if (race_circuit == 2) angle = (f32)((f64)place->heading + HALF_TURN);
    else angle = place->heading;
    wall_x = sine_of(angle);
    wall_z = cosine_of(angle);
    angle = (f32)((f64)camera_heading[c] * PIT_RADIANS);
    delta_z = cosine_of(angle);
    delta_x = sine_of(angle);
    sine = wall_x * delta_z - wall_z * delta_x;
    cosine = wall_z * delta_z + wall_x * delta_x;
    /* The port's distance setting has only ever scaled X here. */
    camera_x[c] = lambo_race_camera_distance((f32)camera_distance[c]) * sine + place->x;
    camera_y[c] = place->y + 300.0f;
    camera_z[c] = (f32)camera_distance[c] * cosine + place->z;
    racer->last_sector = racer->sector;
    push_from_wall(racer, PIT_SIDE_CLEARANCE);
    push_from_wall(racer, -PIT_SIDE_CLEARANCE);

    local_x = camera_target_x[c] = scaled(place->x, SCALE(PIT_SCALES, 0));
    local_y = camera_target_y[c] = scaled(place->y + 100.0f, SCALE(PIT_SCALES, 1));
    local_z = camera_target_z[c] = scaled(place->z, SCALE(PIT_SCALES, 2));
    scale_eye(PIT_SCALES);
    /* The up vector's Y stays the drop to the target, not the lean's cosine. */
    find_lean(vehicle, PIT_ROLL_RADIANS, 0.0f);
    look_with_lean();
}

static s16 settle_step(void) {
    return (s16)(20 * picture_quarters());
}

/* Move the chase distance toward the view's setting, 80 units an update. */
static void settle_distance(const Racer *racer) {
    if (racer->status == RACER_RUNNING && pause_menu == 0)
        camera_view[now_channel] = (s16)lambo_race_camera_view(now_channel, camera_view[now_channel]);
    if (player_count == 2 && split_layout == 1) wanted_distance = 5;
    else wanted_distance = player_count;
    wanted_distance = default_distance(camera_view[now_channel], wanted_distance);
    shown_distance = (s16)camera_distance[now_channel];
    eye_height = view_height[camera_view[now_channel]];
    if (shown_distance != wanted_distance && pause_menu == 0 && race_phase != PHASE_INTRO &&
        racer->status != RACER_FINISHED) {
        if (wanted_distance < shown_distance) {
            shown_distance -= settle_step();
            if (shown_distance < wanted_distance) shown_distance = wanted_distance;
        } else {
            shown_distance += settle_step();
            if (wanted_distance < shown_distance) shown_distance = wanted_distance;
        }
        camera_distance[now_channel] = (u16)shown_distance;
    }
    look_z = 0.0f;
    look_x = 0.0f;
    look_y = 100.0f;
}

static void run_demo_shot(void) {
    const DemoShot *shot;

    demo_shot_ticks -= 1;
    if (demo_shot_ticks < 0 && demo_timer >= 16) {
        demo_scene += 1;
        if (demo_scene >= DEMO_SHOTS) demo_scene = 0;
        demo_shot_ticks = demo_shots[demo_scene].ticks;
    }
    shot = &demo_shots[demo_scene];
    camera_heading[now_channel] = shot->heading;
    camera_distance[now_channel] = shot->distance;
    eye_height = shot->height;
    look_x = shot->look_offset_x;
    look_y = shot->look_offset_y;
    look_z = shot->look_offset_z;
}

static s32 is_looking_back(void) {
    return is_channel_looking_back(viewport);
}

/* The player's own camera movement, and the movement that follows the car.
 * Looking back is a fixed view, and pause menu 2 moves the camera itself and
 * reads its position back. */
static f32 orbit(s32 part) {
    if (race_mode == MODE_DEMO || pause_menu == PAUSE_VIEW || is_looking_back()) return 0.0f;
    return lambo_race_camera_orbit(now_channel, part);
}

/* The player's tilt and zoom, about the point the camera looks at. Returns the
 * distance behind the car, and in *rise the height added to the view's own. */
static f32 tilted_reach(f32 pitch, f32 zoom, f32 *rise) {
    const f32 distance = lambo_race_camera_distance((f32)camera_distance[now_channel]);
    const f32 lift = lambo_race_camera_height((f32)eye_height) - look_y;
    const f32 tilt = (f32)((f64)pitch * CHASE_RADIANS);
    const f32 tilt_sine = sine_of(tilt), tilt_cosine = cosine_of(tilt);
    const f32 least = distance < ORBIT_REACH_MIN ? distance : ORBIT_REACH_MIN;
    f32 behind = distance * tilt_cosine - lift * tilt_sine;

    /* Never above or past the car: the view needs a horizontal direction. */
    if (behind < least) behind = least;
    *rise = (lift * tilt_cosine + distance * tilt_sine) * (1.0f + zoom) - lift;
    return behind * (1.0f + zoom);
}

/* The part of the way to the car's course that the camera turns for this picture. The
 * parts of one update leave what the original's one step leaves: 1 - (1 - 0.15)^part. */
static f64 course_gain(void) {
    switch (picture_quarters()) {
    case 1: return 0.0398131;
    case 2: return 0.0780456;
    case 3: return 0.1147513;
    default: return COURSE_GAIN;
    }
}

/* Turn the camera toward the car's course, at most four degrees behind. */
static void follow_course(const Vehicle *vehicle) {
    const s16 c = now_channel;

    wall_x = camera_course_x[c];
    wall_z = camera_course_z[c];
    delta_x = vehicle->facing_x + vehicle->velocity_x;
    delta_z = vehicle->facing_z + vehicle->velocity_z;
    work = 1.0f / square_root(length_squared(delta_x, delta_z));
    delta_x = delta_x * work;
    delta_z = delta_z * work;
    sine = (f32)((f64)(wall_x * delta_z - wall_z * delta_x) * course_gain());
    if (COURSE_DEAD_NEGATIVE < (f64)sine && (f64)sine < COURSE_DEAD_POSITIVE) {
        cosine = 1.0f;
        sine = 0.0f;
    } else {
        cosine = square_root(1.0f - sine * sine);
    }
    near_x = lag_sine[c];
    near_z = lag_cosine[c];
    delta_z = near_z * cosine + near_x * sine;
    delta_x = near_x * cosine - near_z * sine;
    if ((f64)delta_z < LAG_LIMIT) {
        delta_z = LAG_LIMIT_COSINE;
        delta_x = 0.0f < delta_x ? LAG_LIMIT_SINE : LAG_LIMIT_NEGATIVE;
    }
    lag_sine[c] = delta_x;
    lag_cosine[c] = delta_z;
    delta_z = wall_z * cosine + wall_x * sine;
    delta_x = wall_x * cosine - wall_z * sine;
    sine = camera_course_x[c] = delta_x;
    cosine = camera_course_z[c] = delta_z;

    angle = (f32)(((f64)camera_heading[c] + (f64)orbit(CAMERA_ORBIT_YAW)) * CHASE_RADIANS);
    tangent_x = cosine_of(angle);
    tangent_z = sine_of(angle);
    sine = delta_x * tangent_x - delta_z * tangent_z;
    cosine = delta_z * tangent_x + delta_x * tangent_z;
}

/* Returns the height that the player's movement adds. */
static f32 place_chase_camera(const Vehicle *vehicle, Racer *racer) {
    const s16 c = now_channel;
    const f32 pitch = orbit(CAMERA_ORBIT_PITCH), zoom = orbit(CAMERA_ORBIT_ZOOM);
    const f32 aside = orbit(CAMERA_SWAY) + orbit(CAMERA_SHAKE_X);
    f32 rise = 0.0f;

    delta_x = vehicle->position_x - camera_x[c];
    delta_z = vehicle->position_z - camera_z[c];
    if (square_root(length_squared(delta_x, delta_z)) <
        (f32)(camera_distance[c] + 250) + (f32)camera_distance[c] * zoom) {
        racer->last_sector = (s16)track_sector(viewport_vehicle, racer->last_sector, camera_x[c], camera_z[c]);
    } else {
        racer->last_sector = racer->sector;
    }
    if (is_looking_back()) {
        camera_x[c] = (f32)camera_distance[c] * sine + vehicle->position_x;
        camera_z[c] = (f32)camera_distance[c] * cosine + vehicle->position_z;
    } else if (pitch == 0.0f && zoom == 0.0f) {
        camera_x[c] = vehicle->position_x - lambo_race_camera_distance((f32)camera_distance[c]) * sine;
        camera_z[c] = vehicle->position_z - lambo_race_camera_distance((f32)camera_distance[c]) * cosine;
    } else {
        const f32 behind = tilted_reach(pitch, zoom, &rise);
        camera_x[c] = vehicle->position_x - behind * sine;
        camera_z[c] = vehicle->position_z - behind * cosine;
    }
    /* Before the walls are tested, so that they still hold the camera in. */
    if (aside != 0.0f) {
        camera_x[c] = camera_x[c] + cosine * aside;
        camera_z[c] = camera_z[c] - sine * aside;
    }
    return rise + orbit(CAMERA_SHAKE_Y);
}

/* While pause menu 2 moves the camera, a wall changes the chosen distance and
 * heading too, so the next update starts from the pushed position. */
static void adopt_position(const Vehicle *vehicle) {
    const s16 c = now_channel;

    delta_x = vehicle->position_x - camera_x[c];
    delta_z = vehicle->position_z - camera_z[c];
    work = square_root(length_squared(delta_x, delta_z));
    camera_distance[c] = (u16)to_unsigned(work);
    work = 1.0f / work;
    delta_x = delta_x * work;
    delta_z = delta_z * work;
    tangent_x = vehicle->facing_x + vehicle->velocity_x;
    tangent_z = vehicle->facing_z + vehicle->velocity_z;
    work = 1.0f / square_root(length_squared(tangent_x, tangent_z));
    tangent_x = tangent_x * work;
    tangent_z = tangent_z * work;
    cosine = delta_x * tangent_x + delta_z * tangent_z;
    sine = delta_z * tangent_x - delta_x * tangent_z;
    camera_heading[c] = (s16)(s32)direction_degrees(cosine, sine);
}

/* Ease the camera to its height above the car and keep it off the ground. */
static void raise_camera(const Vehicle *vehicle, f32 rise) {
    const s16 c = now_channel;

    local_x = camera_x[c];
    local_z = camera_z[c];
    camera_y[c] = vehicle->position_y + lambo_race_camera_height((f32)eye_height);
    find_ground_height();
    camera_segments[c] = ((Sector *)ground_sector)->segment;
    delta_y = camera_y[c] - (vehicle->position_y + (f32)eye_height);
    reach = (f32)((f64)delta_y * CLIMB_GAIN);
    if (40.0f < reach) reach = 40.0f;
    if (reach < -40.0f) reach = -40.0f;
    if (reach < 2.0f && -2.0f < reach) reach = 0.0f;
    camera_y[c] = camera_y[c] + reach + rise;
    if (camera_y[c] < local_y + 50.0f) camera_y[c] = local_y + 50.0f;
    camera_ceiling[c] = (s16)(s32)camera_y[c];
}

static void run_chase_camera(const Vehicle *vehicle, Racer *racer) {
    const s16 c = now_channel;
    f32 rise;

    follow_course(vehicle);
    rise = place_chase_camera(vehicle, racer);
    if (push_from_wall(racer, CHASE_SIDE_CLEARANCE) && pause_menu == PAUSE_VIEW) adopt_position(vehicle);
    if (push_from_wall(racer, -CHASE_SIDE_CLEARANCE) && pause_menu == PAUSE_VIEW) adopt_position(vehicle);
    raise_camera(vehicle, rise);

    local_x = look_x;
    local_y = 0.0f;
    local_z = look_z;
    turn_point_with_car(viewport_vehicle);
    local_x = camera_target_x[c] = scaled(vehicle->position_x + local_x, SCALE(CHASE_SCALES, 0));
    local_y = camera_target_y[c] = scaled(vehicle->position_y + look_y, SCALE(CHASE_SCALES, 1));
    local_z = camera_target_z[c] = scaled(vehicle->position_z + local_z, SCALE(CHASE_SCALES, 2));
    scale_eye(CHASE_SCALES);
    find_lean(vehicle, CHASE_ROLL_RADIANS, orbit(CAMERA_LEAN));
    delta_y = cosine_of(angle);
    look_with_lean();
}

/* Turn the cockpit view about the driver. The ground query has reused local_x
 * and local_z by now, so the target comes from camera_target_*. */
static void look_around(void) {
    const s16 c = now_channel;
    const f32 yaw = orbit(CAMERA_ORBIT_YAW), pitch = orbit(CAMERA_ORBIT_PITCH);
    f32 ahead_x, ahead_y, ahead_z, turn_sine, turn_cosine;

    if (yaw == 0.0f && pitch == 0.0f) return;
    ahead_x = camera_target_x[c] - camera_x[c];
    ahead_y = local_y - camera_y[c];
    ahead_z = camera_target_z[c] - camera_z[c];
    angle = (f32)((f64)yaw * CHASE_RADIANS);
    turn_sine = sine_of(angle);
    turn_cosine = cosine_of(angle);
    /* The road's slope ahead fades out as the view turns to the side. */
    ahead_y = ahead_y * turn_cosine;
    if (pitch != 0.0f) {
        const f32 tilt = (f32)((f64)pitch * CHASE_RADIANS);
        ahead_y = ahead_y - COCKPIT_SIGHT * sine_of(tilt) / cosine_of(tilt);
    }
    local_x = camera_target_x[c] = camera_x[c] + ahead_x * turn_cosine - ahead_z * turn_sine;
    local_y = camera_y[c] + ahead_y;
    local_z = camera_target_z[c] = camera_z[c] + ahead_z * turn_cosine + ahead_x * turn_sine;
}

/* The driver's place in car space, or a place on the hood or the front bumper. */
static void place_mount(void) {
    local_x = 0.0f;
    switch (camera_mount_of(now_channel)) {
    case CAMERA_MOUNT_HOOD:
        /* The nose of these cars is one steep plane up to the roof. Lower than this,
         * the camera is behind that plane and sees through the bodywork. */
        local_y = 134.0f;
        local_z = -5.0f;
        break;
    case CAMERA_MOUNT_BUMPER:
        local_y = 45.0f;
        local_z = 200.0f;
        break;
    default:
        local_y = 80.0f;
        local_z = 50.0f;
        break;
    }
}

/* Fixed to the car, leaning fully with it. */
static void run_cockpit_camera(const Vehicle *vehicle, Racer *racer) {
    const s16 c = now_channel;

    racer->last_sector = racer->sector;
    camera_segments[c] = sectors[racer->sector].segment;
    camera_ceiling[c] = (s16)(s32)(vehicle->position_y + (f32)eye_height);
    place_mount();
    turn_point_with_car(viewport_vehicle);
    camera_x[c] = vehicle->position_x + local_x;
    camera_y[c] = vehicle->position_y + local_y + orbit(CAMERA_SHAKE_Y);
    camera_z[c] = vehicle->position_z + local_z;
    local_y = 0.0f;
    local_x = 0.0f;
    local_z = is_looking_back() ? -1000.0f : 1000.0f;
    turn_point_with_car(viewport_vehicle);
    local_x = camera_target_x[c] = local_x + vehicle->position_x;
    local_z = camera_target_z[c] = local_z + vehicle->position_z;
    find_ground_height();
    local_y = local_y + 50.0f;
    look_around();
    local_x = camera_target_x[c] = scaled(camera_target_x[c], SCALE(COCKPIT_SCALES, 0));
    local_y = camera_target_y[c] = scaled(local_y, SCALE(COCKPIT_SCALES, 1));
    local_z = camera_target_z[c] = scaled(camera_target_z[c], SCALE(COCKPIT_SCALES, 2));
    scale_eye(COCKPIT_SCALES);
    tangent_x = vehicle->ground_normal_neg_x;
    tangent_y = vehicle->ground_normal_y;
    tangent_z = vehicle->ground_normal_z;
    make_view_matrix(view_matrix, near_x, near_y, near_z, local_x, local_y, local_z,
                  -tangent_x, tangent_y, tangent_z);
    find_forward();
    camera_course_x[c] = vehicle->facing_x;
    camera_course_z[c] = vehicle->facing_z;
    cosine = tangent_y;
    find_roll();
    delta_x = near_x - camera_target_x[c];
    delta_y = near_y - camera_target_y[c];
    delta_z = near_z - camera_target_z[c];
    find_sky_pitch();
}

/* The replay's and the photo mode's camera, placed by the host and held inside the walls
 * and above the ground like the chase camera. */
static void run_watch_camera(const Vehicle *vehicle, Racer *racer) {
    const s16 c = now_channel, own_sector = racer->sector;

    /* The ground query starts at the racer's sector. */
    racer->sector = (s16)(s32)lambo_watch(WATCH_SECTOR);
    if (lambo_watch(WATCH_HOOD) != 0.0f) {
        run_cockpit_camera(vehicle, racer);
        racer->sector = own_sector;
        return;
    }
    camera_x[c] = lambo_watch(WATCH_EYE_X);
    camera_z[c] = lambo_watch(WATCH_EYE_Z);
    camera_target_x[c] = lambo_watch(WATCH_TARGET_X);
    camera_target_y[c] = lambo_watch(WATCH_TARGET_Y);
    camera_target_z[c] = lambo_watch(WATCH_TARGET_Z);
    sine = camera_target_x[c] - camera_x[c];
    cosine = camera_target_z[c] - camera_z[c];
    work = length_squared(sine, cosine);
    if (work > 0.0f) {
        work = 1.0f / square_root(work);
        sine = sine * work;
        cosine = cosine * work;
    } else {
        /* Right above the car there is no such direction. */
        sine = vehicle->facing_x;
        cosine = vehicle->facing_z;
    }
    racer->last_sector = (s16)track_sector(viewport_vehicle, racer->sector, camera_x[c], camera_z[c]);
    push_from_wall(racer, CHASE_SIDE_CLEARANCE);
    push_from_wall(racer, -CHASE_SIDE_CLEARANCE);

    local_x = camera_x[c];
    local_z = camera_z[c];
    find_ground_height();
    camera_segments[c] = ((Sector *)ground_sector)->segment;
    camera_y[c] = lambo_watch(WATCH_EYE_Y);
    if (lambo_watch(WATCH_ABOVE_GROUND) != 0.0f) camera_y[c] = camera_y[c] + local_y;
    else if (camera_y[c] < local_y + WATCH_GROUND_CLEARANCE) camera_y[c] = local_y + WATCH_GROUND_CLEARANCE;
    camera_ceiling[c] = (s16)(s32)camera_y[c];

    local_x = camera_target_x[c] = scaled(camera_target_x[c], SCALE(CHASE_SCALES, 0));
    local_y = camera_target_y[c] = scaled(camera_target_y[c], SCALE(CHASE_SCALES, 1));
    local_z = camera_target_z[c] = scaled(camera_target_z[c], SCALE(CHASE_SCALES, 2));
    scale_eye(CHASE_SCALES);
    find_forward();
    find_sky_pitch();
    sky_roll = lambo_watch(WATCH_ROLL);
    angle = (f32)((f64)sky_roll * F64_AT(CHASE_ROLL_RADIANS));
    delta_y = cosine_of(angle);
    look_with_lean();
    racer->sector = own_sector;
}

__attribute__((section(".recomp_patch")))
void update_race_camera(void) {
    const Vehicle *vehicle = &vehicles[viewport_vehicle];
    Racer *racer = &racers[now_channel];

    if (pause_menu == PAUSE_WATCH) {
        run_watch_camera(vehicle, racer);
    } else if (race_phase == PHASE_INTRO) {
        run_intro_camera(vehicle, racer);
    } else if (racer->pit_view != 0) {
        run_pit_camera(vehicle, racer);
    } else {
        if (race_mode != MODE_DEMO) settle_distance(racer);
        else run_demo_shot();
        if (camera_distance[now_channel] >= COCKPIT_DISTANCE) run_chase_camera(vehicle, racer);
        else run_cockpit_camera(vehicle, racer);
    }
    camera_bearing[now_channel] = (s16)(s32)direction_degrees(camera_forward_z[now_channel],
                                                          camera_forward_x[now_channel]);
    lambo_race_seam(RACE_SEAM_CAMERA_DONE);
}
