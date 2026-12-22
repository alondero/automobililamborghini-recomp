#include "display_list.h"

/* Recovered USA minimap, func_80054FFC, runtime 0x800543FC..0x80055718
 * (ROM 0x54FFC..0x56318). The 2D dispatcher calls it for each map on screen:
 * the outline of the circuit, turned with the view, then a square for every
 * racer and a number over each human player.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define circuit_outline ((const u32 *)0x801265b0u)      /* texture, by circuit */
#define OUTLINE_STATE_LIST 0x80167130u
#define OUTLINE_VERTICES 0x80166fb0u
#define NUMBER_PALETTE 0x801652e8u
#define NUMBER_TEXTURE 0x801652d0u
#define ARROW_PALETTE 0x80165350u
#define ARROW_TEXTURE 0x801652f8u
#define SHADOW_COLOR 0x040404a0u
#define OUTLINE_COLOR 0xf8f8ffe4u
#define WHITE 0xffffffffu
#define PLAIN_COLOR 0xfffcf238u         /* combine modes */
#define FLAT_COLOR 0xfffff638u

/* Square colours by racer, eight of each. */
#define square_red ((const u8 *)0x80166f58u)
#define square_green ((const u8 *)0x80166f60u)
#define square_blue ((const u8 *)0x80166f68u)

#define frame_buffer S16_AT(0x8008c184u)
#define FIRST_COMPUTER_CHANNEL 5
#define square_x S16_AT(0x800987a0u)
#define square_y S16_AT(0x800987e0u)
#define MAP_SCALE_X F64_AT(0x8008e5c0u)         /* 0.061 pixels to a world unit */
#define MAP_SCALE_Z F64_AT(0x8008e5c8u)         /* 0.061 */

void func_800751E4(u32 matrix, f32 x, f32 y, f32 z);    /* scale */

/* The outline scale of an imported course, 100 for the game's own. */
s32 lambo_get_map_percent(void);

typedef struct {
    f32 x, y, turn_sine, turn_cosine, zoom;
} Map;

static void select_outline(void) {
    draw_command(0x06000000u, OUTLINE_STATE_LIST);
    draw_command(0xfd700000u, circuit_outline[race_circuit]);
    draw_command(0xf5700000u, 0x0705c170u);
    load_sync();
    draw_command(0xf3000000u, 0x0763f19au);
    pipe_sync();
    draw_command(0xf5600a00u, 0x0005c170u);
    draw_command(0xf2000000u, 0x0013c13cu);
}

/* Ten matrix units make a pixel, from the middle of the screen. */
static void draw_outline(const Map *map, f32 left, f32 top, u32 color) {
    func_80075278(matrix_at(matrix_index), (left + map->x) * 10.0f, (top - map->y) * 10.0f, 0.0f);
    add_matrix(PUSH_LOAD_MATRIX);
    func_80076024(matrix_at(matrix_index), angle, 0.0f, 0.0f, 1.0f);
    add_matrix(MULTIPLY_MATRIX);
    func_800751E4(matrix_at(matrix_index), map->zoom, map->zoom, 1.0f);
    add_matrix(MULTIPLY_MATRIX);
    pipe_sync();
    draw_command(0xfa000000u, color);
    draw_command(LOAD_FOUR_VERTICES, OUTLINE_VERTICES);
    draw_square();
}

static void select_numbers(void) {
    pipe_sync();
    set_combine(PLAIN_COLOR);
    draw_command(0xba000c02u, 0);       /* no texture filter */
    draw_command(0xba001301u, 0);       /* no perspective */
    set_palette_mode(0x8000u);
    load_palette(0, NUMBER_PALETTE);
    draw_command(0xfd500000u, NUMBER_TEXTURE);
    draw_command(0xf5500000u, 0x0700c040u);
    load_sync();
    draw_command(0xf3000000u, 0x07003800u);
    pipe_sync();
    draw_command(0xf5400200u, 0x0000c040u);
    draw_command(0xf2000000u, 0x0001c004u);
    load_palette(1, ARROW_PALETTE);
    draw_command(0xfd500000u, ARROW_TEXTURE);
    draw_command(0xf5500010u, 0x0700c050u);
    load_sync();
    draw_command(0xf3000000u, 0x07027400u);
    pipe_sync();
    draw_command(0xf5400410u, 0x0110c050u);
    draw_command(0xf2000000u, 0x0107c010u);
}

static u32 corner(s32 x, s32 y) {
    return ((u32)(x * 4) & 0xfff) << 12 | ((u32)(y * 4) & 0xfff);
}

/* Offsets from the racer's pixel; texture_s is in the upper half. */
static void draw_rectangle(s32 left, s32 top, s32 right, s32 bottom, u32 tile, u32 texture) {
    draw_command(0xe4000000u | corner(square_x + right, square_y + bottom),
                 tile << 24 | corner(square_x + left, square_y + top));
    draw_command(0xb4000000u, texture);
    draw_command(0xb3000000u, 0x04000400u);
}

/* The leader's square flashes white on every other frame. */
static u32 square_color(void) {
    if (racers[counter + 1].rank == 1 && frame_buffer == 0) return WHITE;
    const s32 color = counter & 7;
    return (u32)square_red[color] << 24 | (u32)square_green[color] << 16 |
           (u32)square_blue[color] << 8 | 0xffu;
}

static void draw_racer(const Map *map, f64 course_scale) {
    from_waypoint = racers[counter + 1].waypoint;
    near_x = (f32)((f64)waypoints[from_waypoint].x * (MAP_SCALE_X * course_scale) * (f64)map->zoom);
    near_y = (f32)((f64)waypoints[from_waypoint].z * (MAP_SCALE_Z * course_scale) * (f64)map->zoom);
    square_x = (s16)(s32)(map->x - (near_x * map->turn_cosine - near_y * map->turn_sine));
    square_y = (s16)(s32)(map->y - (near_y * map->turn_cosine + near_x * map->turn_sine));
    pipe_sync();
    draw_command(0xfc11ffffu, FLAT_COLOR);
    draw_command(0xfa000000u, square_color());
    draw_rectangle(0, -1, 2, 1, 0, 0);
    const s16 channel = vehicles[vehicle_of_channel[counter + 1]].channel;
    if (channel >= FIRST_COMPUTER_CHANNEL) return;
    scratch = (s16)((channel - 1) << 8);
    pipe_sync();
    set_combine(PLAIN_COLOR);
    draw_rectangle(3, -4, 11, 1, 1, (u32)(u16)scratch << 16);
}

__attribute__((section(".recomp_patch")))
void func_80054FFC(f32 x, f32 y, f32 turn_sine, f32 turn_cosine, f32 zoom, s32 shadow) {
    const Map map = {x, y, turn_sine, turn_cosine, zoom};
    angle = func_80037F5C(-turn_cosine, turn_sine);
    select_outline();
    if ((s16)shadow != 0) draw_outline(&map, -158.0f, 119.0f, SHADOW_COLOR);
    draw_outline(&map, -160.0f, 120.0f, OUTLINE_COLOR);
    select_numbers();
    const f64 course_scale = (f64)lambo_get_map_percent() / 100.0;
    for (counter = (s16)(field_size - 1); counter >= 0; --counter) draw_racer(&map, course_scale);
}
