#include "display_list.h"
#include "native_ticks.h"

/* Recovered USA rev counter, draw_rev_counter, runtime 0x80055718..0x800577B8
 * (ROM 0x56318..0x583B8): the dial, its shift light and needle, and the speed
 * and gear inside it. The 2D dispatcher calls it on the game thread.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define light_level(player) S16_AT(0x80098600u + (u32)((s32)(player) * 2))
#define MPH_PER_KMH F64_AT(0x8008e5d0u)         /* 0.621 */
#define DEGREES_PER_REV F64_AT(0x8008e5d8u)     /* 0.0225 */
#define NEEDLE_START F64_AT(0x8008e5e0u)        /* 45.0 */

#define LIGHT_MARGIN 100.0f     /* rev/min below the shift speed */
#define LIGHT_RISE 24
#define LIGHT_FALL 40
#define TOP_GEAR_PICTURE 3
#define FULL_SIZE 0x04000400u   /* texture step of one texel for each pixel */

/* How the RDP loads one picture and samples it. */
typedef struct {
    u32 picture;
    u32 load_tile, load_size;
    u32 draw_format, draw_tile, draw_size;
} Picture;

static void load_picture(u32 format, const Picture *p) {
    draw_command(SET_PICTURE | format, p->picture);
    draw_command(SET_TILE | format, p->load_tile);
    load_sync();
    draw_command(LOAD_BLOCK, p->load_size);
    pipe_sync();
    draw_command(p->draw_format, p->draw_tile);
    draw_command(SET_TILE_SIZE, p->draw_size);
}

/* Corners are in quarter pixels from the dial's corner. */
typedef struct {
    s16 left, top, right, bottom;
} Box;

static u32 corner(s32 x, s32 y) {
    return ((u32)x & 0xfff) << 12 | ((u32)y & 0xfff);
}

static void draw_box(s32 x, s32 y, Box box, u32 texture_start, u32 step) {
    draw_command(TEXTURED_RECTANGLE | corner(x + box.right, y + box.bottom), corner(x + box.left, y + box.top));
    draw_command(RECTANGLE_TEXEL, texture_start);
    draw_command(RECTANGLE_STEP, step);
}

/* Pictures and vertices in the shared assets. The dial comes in six pieces. */
#define DIAL_TOP 0x80160140u
#define DIAL_LEFT 0x80160508u
#define DIAL_UPPER_MIDDLE 0x80161350u
#define DIAL_LOWER_MIDDLE 0x80162358u
#define DIAL_RIGHT 0x80163360u
#define DIAL_FAR_RIGHT 0x80164368u
#define SHIFT_LIGHT 0x801265d0u
#define MPH_PLATE 0x80164ea8u
#define MPH_PLATE_PALETTE 0x80164f90u
#define NEEDLE 0x80164e70u
#define NEEDLE_PALETTE 0x80164e98u
#define NEEDLE_VERTICES 0x80166f70u

#define TRUE_COLOR 0x00180000u
#define PALETTE 0x00500000u
#define DIAL_PARTS 6
static const struct {
    Picture picture;
    Box box;
} dial[DIAL_PARTS] = {
    {{DIAL_TOP, 0x0700c060u, 0x070ef067u, SET_TILE | PIXELS_COLOR_32 | TILE_LINE(10), 0x0000c060u, 0x0009c014u}, {80, 0, 240, 24}},
    {{DIAL_LEFT, 0x07018040u, 0x0738f100u, SET_TILE | PIXELS_COLOR_32 | TILE_LINE(4), 0x00018040u, 0x0003c0e0u}, {0, 40, 64, 268}},
    {{DIAL_UPPER_MIDDLE, 0x07014050u, 0x073ff080u, SET_TILE | PIXELS_COLOR_32 | TILE_LINE(8), 0x00014050u, 0x0007c07cu}, {64, 24, 192, 152}},
    {{DIAL_LOWER_MIDDLE, 0x07014050u, 0x073ff080u, SET_TILE | PIXELS_COLOR_32 | TILE_LINE(8), 0x00014050u, 0x0007c07cu}, {64, 152, 192, 280}},
    {{DIAL_RIGHT, 0x07018050u, 0x073ff100u, SET_TILE | PIXELS_COLOR_32 | TILE_LINE(4), 0x00018050u, 0x0003c0fcu}, {192, 24, 256, 280}},
    {{DIAL_FAR_RIGHT, 0x07018040u, 0x072bf100u, SET_TILE | PIXELS_COLOR_32 | TILE_LINE(4), 0x00018040u, 0x0003c0acu}, {256, 44, 320, 220}},
};
static const Picture shift_light =
    {SHIFT_LIGHT, 0x07014050u, 0x073ff080u, SET_TILE | PIXELS_COLOR_32 | TILE_LINE(8), 0x00014050u, 0x0007c07cu};
static const Picture mph_plate =
    {MPH_PLATE, 0x0700c050u, 0x0706f200u, SET_TILE | PIXELS_PALETTE_8 | TILE_LINE(4), 0x0000c050u, 0x0007c018u};
static const Picture gear_gate =
    {GEAR_GATE, 0x07050170u, 0x070bf156u, SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(6), 0x00050170u, 0x0017c01cu};
static const Picture needle =
    {NEEDLE, 0x07048150u, 0x0700f400u, SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(2), 0x00048150u, 0x0007c004u};

static void draw_dial(s32 x, s32 y) {
    pipe_sync();
    draw_command(SET_TEXTURE_FILTER, FILTER_NONE);               /* no texture filter */
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);               /* no perspective */
    set_palette_mode(0);
    set_render_mode(0x0c184240u);
    set_combine(0xfffcf238u);
    for (s32 i = 0; i < DIAL_PARTS; ++i) {
        load_picture(TRUE_COLOR, &dial[i].picture);
        draw_box(x, y, dial[i].box, 0, FULL_SIZE);
    }
}

/* The light fades in near the shift speed and out below it. */
static void draw_shift_light(s32 player, s32 x, s32 y, f32 revs, f32 shift_revs) {
    const s32 near_shift = shift_revs - LIGHT_MARGIN <= revs;
    if (!near_shift && light_level(player) == 0) return;
    pipe_sync();
    load_picture(TRUE_COLOR, &shift_light);
    draw_command(SET_PRIMITIVE_COLOR, 0xffffff00u | ((u32)light_level(player) & 0xff));
    draw_command(SET_COMBINE | 0xff97ff, 0xfffcfe38u);
    draw_box(x, y, (Box){138, 60, 178, 100}, 0, 0x0ccc0cccu);
    if (!is_last_tick()) return;
    if (near_shift) {
        light_level(player) = (s16)(light_level(player) + LIGHT_RISE);
        if (light_level(player) >= 256) light_level(player) = 255;
    } else {
        light_level(player) = (s16)(light_level(player) - LIGHT_FALL);
        if (light_level(player) < 0) light_level(player) = 0;
    }
}

/* Covers the unit on the dial when speeds are in miles. */
static void draw_mph_plate(s32 x, s32 y) {
    draw_command(SET_PICTURE | PIXELS_COLOR_16, MPH_PLATE_PALETTE);     /* all 256 colours */
    tile_sync();
    draw_command(SET_TILE | TILE_PALETTES, 0x07000000u);
    load_sync();
    draw_command(LOAD_PALETTE, 0x073fc000u);
    pipe_sync();
    load_picture(PALETTE, &mph_plate);
    draw_box(x, y, (Box){212, 184, 300, 212}, 0, FULL_SIZE);
}

static void draw_gear_gate(s32 x, s32 y, s32 gear) {
    scratch = (s16)(gear - 1);
    if ((s16)(gear - 1) >= 4) scratch = TOP_GEAR_PICTURE;
    pipe_sync();
    load_palette(0, GEAR_GATE_PALETTE);
    load_picture(PALETTE, &gear_gate);
    draw_box(x, y, (Box){140, 228, 220, 260}, (u32)(scratch * 768) << 16, FULL_SIZE);
}

static void draw_needle(s32 x, s32 y, f32 revs) {
    pipe_sync();
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_ON);
    load_palette(0, NEEDLE_PALETTE);
    load_picture(PALETTE, &needle);
    work = (f32)((f64)revs * DEGREES_PER_REV - NEEDLE_START);
    make_move_matrix(matrix_at(matrix_index), (f32)(x * 10 - 1200), (f32)(-y * 10 + 830), 0.0f);
    add_matrix(PUSH_LOAD_MATRIX);
    make_turn_matrix(matrix_at(matrix_index), work, 0.0f, 0.0f, -1.0f);
    add_matrix(MULTIPLY_MATRIX);
    draw_command(LOAD_FOUR_VERTICES, NEEDLE_VERTICES);
    draw_square();
    draw_command(RUN_LIST, LIST_SMALL_FONT);
}

static void add_character(s32 character) {
    text_buffer_signed[scratch] = (s8)character;
    ++scratch;
}

__attribute__((section(".recomp_patch")))
void draw_rev_counter(s32 player_argument, s32 x_argument, s32 y_argument, f32 speed, f32 revs,
                   f32 shift_revs, s32 gear_argument) {
    const s32 player = (s16)player_argument, gear = (s16)gear_argument;
    s32 x = (s16)(x_argument * 4), y = (s16)(y_argument * 4);
    draw_dial(x, y);
    draw_shift_light(player, x, y, revs, shift_revs);
    pipe_sync();
    set_palette_mode(0x8000u);
    set_combine(0xfffcf238u);
    if (show_mph != 0) {
        draw_mph_plate(x, y);
        speed = (f32)((f64)speed * MPH_PER_KMH);
    }
    if (gear != 0) draw_gear_gate(x, y, gear);
    x >>= 2;
    y >>= 2;
    draw_needle(x, y, revs);
    write_number((s32)speed, 3, 0);
    draw_small_text((u32)text_buffer_signed, x + 51, y + 38, 0);
    scratch = 0;
    if (gear != 0) {
        add_character(gear + '0');
    } else {
        add_character(' ');
        add_character('N');
    }
    text_buffer_signed[scratch] = 0;
    draw_small_text((u32)text_buffer_signed, x + 28, y + 58, 0);
}
