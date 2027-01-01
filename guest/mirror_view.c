#include "game_flow.h"
#include "camera_mount.h"
#include "mirror_view.h"
#include "ghost_car.h"

#ifndef LAMBO_GUEST_VANILLA
/* The port's rear-view mirror: a second, small view of a one-player race, drawn after
 * the world and before the 2D layer when the camera is in the car. The host places the
 * glass, draws its frame and tells the renderer that the picture is reversed. With the
 * setting off, nothing here writes a command or a value. docs/rear-view-mirror.md */

#define INSIDE_CAR 101                  /* as in guest/scene_builder.c */
/* The place of the glass in the car, and how far down it looks a thousand units back. */
#define GLASS_UP 100.0f
#define GLASS_AHEAD 0.0f
#define LOOK_BACK 1000.0f
#define LOOK_DOWN 45.0f
#define EYE_SCALE 0.01f                 /* world units to the units of the view matrix */

#define GFX(word0, word1) do { \
        u32 *command_ = (u32 *)display_list_cursor; \
        display_list_cursor = (u32)(command_ + 2); \
        command_[0] = (u32)(word0); \
        command_[1] = (u32)(word1); \
    } while (0)

void make_view_matrix(u32 matrix, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y, f32 at_z,
                      f32 up_x, f32 up_y, f32 up_z);

typedef struct { f32 x, y, z; } Direction;

/* A direction of the car, in the world's axes. */
static Direction turned_with_car(f32 x, f32 y, f32 z) {
    Direction result;
    local_x = x;
    local_y = y;
    local_z = z;
    turn_point_with_car(viewport_vehicle);
    result.x = local_x;
    result.y = local_y;
    result.z = local_z;
    return result;
}

static s32 is_wanted(void) {
    const Racer *racer = &racers[1];
    if (!lambo_mirror_shown()) return 0;
    if (player_count != 1 || race_mode == MODE_DEMO) return 0;
    if (race_phase != PHASE_COUNTDOWN && race_phase != PHASE_RACING) return 0;
    if (racer->pit_view != 0 || racer->status != RACER_RUNNING) return 0;
    return (s32)camera_distance[1] < INSIDE_CAR && !is_channel_looking_back(1);
}

static void place_glass(void) {
    const Vehicle *car = &vehicles[viewport_vehicle];
    const Direction eye = turned_with_car(0.0f, GLASS_UP, GLASS_AHEAD);
    const Direction sight = turned_with_car(0.0f, -LOOK_DOWN, -LOOK_BACK);
    const Direction up = turned_with_car(0.0f, 1.0f, 0.0f);
    const f32 level = square_root(sight.x * sight.x + sight.z * sight.z);
    const f32 x = camera_x[MIRROR_VIEW] = car->position_x + eye.x;
    const f32 y = camera_y[MIRROR_VIEW] = car->position_y + eye.y;
    const f32 z = camera_z[MIRROR_VIEW] = car->position_z + eye.z;
    camera_forward_x[MIRROR_VIEW] = level > 0.0f ? sight.x / level : -car->facing_x;
    camera_forward_z[MIRROR_VIEW] = level > 0.0f ? sight.z / level : -car->facing_z;
    /* The scene builder leaves out the car that a view is inside of. */
    camera_distance[MIRROR_VIEW] = 0;
    camera_segments[MIRROR_VIEW] = sectors[racers[1].sector].segment;
    make_view_matrix(this_view_matrix, x * EYE_SCALE, y * EYE_SCALE, z * EYE_SCALE,
                     (x + sight.x) * EYE_SCALE, (y + sight.y) * EYE_SCALE, (z + sight.z) * EYE_SCALE,
                     up.x, up.y, up.z);
}

/* Left and right change places: the first entry of the projection scales what is
 * across the view. A fixed-point matrix keeps its fraction sixteen halfwords on. */
static void make_reversed_projection(u32 matrix) {
    s16 *whole = (s16 *)matrix;
    u16 *fraction = (u16 *)(matrix + 32);
    s32 across;
    make_perspective_matrix(matrix, (u32)&perspective_scale, MIRROR_FIELD_OF_VIEW,
                            (f32)MIRROR_WIDTH / (f32)MIRROR_HEIGHT, 1.0f, FAR_PLANE_FULL, 20.0f);
    across = -(s32)((u32)whole[0] << 16 | fraction[0]);
    whole[0] = (s16)(across >> 16);
    fraction[0] = (u16)across;
}

/* What the original's code reads after the views, or in the next update. */
#define SEGMENTS_LISTED 21              /* the room in drawn_segments */
typedef struct {
    s16 number, vehicle, channel, in_task, segments, no_vehicle;
    u16 perspective;
    f32 roll, pitch, heading;
    s16 drawn[SEGMENTS_LISTED];
} MainView;

static void keep_main_view(MainView *kept) {
    s32 i;
    kept->number = viewport;
    kept->vehicle = viewport_vehicle;
    kept->channel = now_channel;
    kept->in_task = task_view;
    kept->segments = drawn_count;
    kept->no_vehicle = vehicle_of_channel[MIRROR_VIEW];
    kept->perspective = perspective_scale;
    kept->roll = sky_roll;
    kept->pitch = sky_pitch;
    kept->heading = sky_heading;
    for (i = 0; i < SEGMENTS_LISTED; ++i) kept->drawn[i] = drawn_segments[i];
}

static void return_to_main_view(const MainView *kept) {
    s32 i;
    viewport = kept->number;
    viewport_vehicle = kept->vehicle;
    now_channel = kept->channel;
    task_view = kept->in_task;
    drawn_count = kept->segments;
    vehicle_of_channel[MIRROR_VIEW] = kept->no_vehicle;
    perspective_scale = kept->perspective;
    sky_roll = kept->roll;
    sky_pitch = kept->pitch;
    sky_heading = kept->heading;
    for (i = 0; i < SEGMENTS_LISTED; ++i) drawn_segments[i] = kept->drawn[i];
}

void draw_mirror(void) {
    MainView kept;
    u32 matrix;
    if (!is_wanted()) return;
    keep_main_view(&kept);
    viewport = MIRROR_VIEW;
    now_channel = MIRROR_VIEW;
    viewport_vehicle = vehicle_of_channel[1];
    vehicle_of_channel[MIRROR_VIEW] = viewport_vehicle;
    task_view = 1;
    drawn_count = 0;
    sky_roll = -sky_roll;
    if (!is_mirror_full()) {
        place_glass();
        matrix = task_matrix(1);
        make_reversed_projection(matrix);
        lambo_flow_seam(FLOW_SEAM_MIRROR_BEGIN);
        GFX(RUN_LIST, LIST_PLAIN_MODES);
        lambo_flow_seam(FLOW_SEAM_SKY_BEGIN);
        GFX(LOAD_PROJECTION, rsp_address(matrix));
        draw_sky();
        lambo_flow_seam(FLOW_SEAM_SKY_END);
        GFX(MULTIPLY_PROJECTION, rsp_address(this_view_matrix));
        GFX(RUN_LIST, LIST_SCENE_MODES);
        draw_scene(static_tail);
        draw_scene(moving_tail);
        draw_ghost_car();
        lambo_flow_seam(FLOW_SEAM_MIRROR_END);
    }
    return_to_main_view(&kept);
}
#endif
