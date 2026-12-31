#include "display_list.h"
#include "menu_input.h"
#include "showroom.h"

/* The car screen as a showroom: the chosen car on a turntable in a dark hall, over the
 * whole picture. The host moves the camera, lights the hall and draws the text. This is
 * the port's own screen; the original one is car_screen() in guest/menu_screens.c, and
 * its items still take the input. docs/showroom.md. */

void begin_menu_frame(f32 eye_x, f32 eye_y, f32 eye_z);
void show_chosen_car(void);
void draw_scene(s16 object);

typedef struct {
    s16 x, y, z, flag, u, v;
    u8 red, green, blue, alpha;
} StageVertex;
_Static_assert(sizeof(StageVertex) == 16, "vertex stride");

#define SPOKES 32
#define RINGS 9
#define FLOOR (-62)                     /* centimetres; the car's middle is at 0 */
#define CAR_FLOOR (-62.0f)
#define WALL 2600
#define DEGREES_TO_TURN 64              /* units of rotation_y in a degree */
#define SMOOTH_COLORS 0x00000205u       /* depth, colours of the vertices, smooth */
#define OPAQUE_WITH_DEPTH 0x00552230u
#define VERTEX_COLOR 0xfffe793cu
#define BLACK 0x000000ffu

/* One point of the hall: distance from the middle, height, colour. `x` and `z` are the
 * direction of its spoke in thousandths. */
#define POINT(x, z, radius, height, red, green, blue) \
    {(s16)((radius) * (x) / 1000), (height), (s16)((radius) * (z) / 1000), 0, 0, 0, (red), (green), (blue), 255}
#define SPOKE(x, z) { \
    POINT(x, z, 0, FLOOR, 66, 69, 78), POINT(x, z, 260, FLOOR, 60, 63, 72), POINT(x, z, 520, FLOOR, 38, 40, 48), \
    POINT(x, z, 900, FLOOR, 23, 24, 30), POINT(x, z, 1500, FLOOR, 14, 15, 20), POINT(x, z, WALL, FLOOR, 12, 13, 18), \
    POINT(x, z, WALL, 90, 26, 28, 38), POINT(x, z, WALL, 500, 13, 14, 20), POINT(x, z, WALL, 2400, 3, 3, 5)}
/* The RSP loads vertices from multiples of 8. */
static const StageVertex stage[SPOKES + 1][RINGS] __attribute__((aligned(8))) = {
    SPOKE(0, 1000), SPOKE(195, 981), SPOKE(383, 924), SPOKE(556, 831),
    SPOKE(707, 707), SPOKE(831, 556), SPOKE(924, 383), SPOKE(981, 195),
    SPOKE(1000, 0), SPOKE(981, -195), SPOKE(924, -383), SPOKE(831, -556),
    SPOKE(707, -707), SPOKE(556, -831), SPOKE(383, -924), SPOKE(195, -981),
    SPOKE(0, -1000), SPOKE(-195, -981), SPOKE(-383, -924), SPOKE(-556, -831),
    SPOKE(-707, -707), SPOKE(-831, -556), SPOKE(-924, -383), SPOKE(-981, -195),
    SPOKE(-1000, 0), SPOKE(-981, 195), SPOKE(-924, 383), SPOKE(-831, 556),
    SPOKE(-707, 707), SPOKE(-556, 831), SPOKE(-383, 924), SPOKE(-195, 981),
    SPOKE(0, 1000),
};

/* The hall's lamps for the car's own shading: from the front and above, and from behind.
 * In the RSP's form: a colour twice, then a direction. */
typedef struct {
    u8 color[4], again[4];
} AmbientLight;
typedef struct {
    u8 color[4], again[4];
    s8 direction[8];
} LampLight;
static const AmbientLight hall_light __attribute__((aligned(8))) = {{76, 78, 88, 0}, {76, 78, 88, 0}};
static const LampLight hall_lamps[2] __attribute__((aligned(8))) = {
    {{150, 146, 138, 0}, {150, 146, 138, 0}, {54, 88, 70, 0}},
    {{112, 116, 128, 0}, {112, 116, 128, 0}, {-60, 66, -88, 0}},
};

static void light_car(void) {
    draw_command(LOAD_LIGHT_1, rsp_address(&hall_lamps[0]));
    draw_command(LOAD_LIGHT_2, rsp_address(&hall_lamps[1]));
    draw_command(LOAD_LIGHT_3, rsp_address(&hall_light));
}

static void draw_stage(void) {
    make_move_matrix(matrix_at(matrix_index), 0.0f, 0.0f, 0.0f);
    add_matrix(PUSH_LOAD_MATRIX);
    draw_command(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
    pipe_sync();
    draw_command(SET_CYCLES, ONE_CYCLE);
    clear_geometry(0x000f3205u);
    set_geometry(SMOOTH_COLORS);
    set_render_mode(OPAQUE_WITH_DEPTH);
    set_combine(VERTEX_COLOR);
    draw_command(TEXTURE_OFF, 0);
    for (s32 spoke = 0; spoke < SPOKES; ++spoke) {
        /* Two spokes lie one behind the other in memory. */
        draw_command(0x04000000u | (2 * RINGS) << 10 | (2 * RINGS * 16 - 1), rsp_address(&stage[spoke][0]));
        for (s32 ring = 0; ring + 1 < RINGS; ++ring) {
            const u32 here = (u32)ring * 2, next = here + 2, beside = here + RINGS * 2, across = beside + 2;
            draw_command(TWO_TRIANGLES | here << 16 | next << 8 | across, here << 16 | across << 8 | beside);
        }
    }
    pipe_sync();
    set_two_cycles();
    draw_command(POP_MATRIX, 0);
}

s32 showroom_open(void) {
    return menu_state.screen >= 13 && menu_state.screen <= 17 && lambo_showroom(SHOWROOM_OPEN) > 0.0f;
}

void draw_showroom(void) {
    begin_menu_frame(lambo_showroom(SHOWROOM_EYE_X), lambo_showroom(SHOWROOM_EYE_Y), lambo_showroom(SHOWROOM_EYE_Z));
    draw_command(SET_FILL_COLOR, BLACK);
    draw_command(RUN_LIST, LIST_FILL_SCREEN);
    draw_command(RUN_LIST, LIST_CLEAR_DEPTH);
    draw_command(RUN_LIST, LIST_SCENE_MODES);
    draw_stage();
    light_car();
    if (menu_state.screen_delta >= 0) show_chosen_car();
    /* The original screen keeps its own pose of the car: nose down, in front of its panel. */
    volatile Vehicle *const car = &vehicles[static_tail];
    const f32 x = car->position_x, y = car->position_y, z = car->position_z;
    const s16 tilt = car->rotation_x, turn = car->rotation_y, moving_turn = vehicles[moving_tail].rotation_y;
    car->position_x = 0.0f;
    car->position_y = CAR_FLOOR;
    car->position_z = 0.0f;
    car->rotation_x = 0;
    car->rotation_y = (s16)(lambo_showroom(SHOWROOM_TURN) * (f32)DEGREES_TO_TURN);
    vehicles[moving_tail].rotation_y = car->rotation_y;
    draw_command(RUN_LIST, LIST_SCENE_MODES);
    now_channel = 1;
    draw_scene(static_tail);
    draw_scene(moving_tail);
    car->position_x = x;
    car->position_y = y;
    car->position_z = z;
    car->rotation_x = tilt;
    car->rotation_y = turn;
    vehicles[moving_tail].rotation_y = moving_turn;
    /* The items read the controller while they are drawn. The host shows them. */
    const u32 first = display_list_cursor;
    draw_menu_items();
    display_list_cursor = first;
    draw_command(RUN_LIST, LIST_PLAIN_MODES);
}
