#include "display_list.h"

/* Recovered USA rev counter, func_80056318, runtime 0x80055718..0x800577B8
 * (ROM 0x56318..0x583B8): the dial, its shift light and needle, and the speed
 * and gear inside it. The 2D dispatcher calls it on the game thread.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define hud_text ((s8 *)0x801797e0u)
#define light_level(player) S16_AT(0x80098600u + (u32)((s32)(player) * 2))
#define show_mph S16_AT(0x800ce802u)
#define MPH_PER_KMH F64_AT(0x8008e5d0u)         /* 0.621 */
#define DEGREES_PER_REV F64_AT(0x8008e5d8u)     /* 0.0225 */
#define NEEDLE_START F64_AT(0x8008e5e0u)        /* 45.0 */

#define LIGHT_MARGIN 100.0f     /* rev/min below the shift speed */
#define LIGHT_RISE 24
#define LIGHT_FALL 40
#define TOP_GEAR_PICTURE 3
#define FULL_SIZE 0x04000400u   /* texture step of one texel for each pixel */

void func_8004D468(u32 string, s32 x, s32 y, s32 flag);     /* small font */
void func_8004DB08(s32 value, s32 digits, s32 flag);        /* into hud_text */

/* How the RDP loads one picture and samples it. */
typedef struct {
    u32 picture;
    u32 load_tile, load_size;
    u32 draw_format, draw_tile, draw_size;
} Picture;

static void load_picture(u32 format, const Picture *p) {
    draw_command(0xfd000000u | format, p->picture);
    draw_command(0xf5000000u | format, p->load_tile);
    load_sync();
    draw_command(0xf3000000u, p->load_size);
    pipe_sync();
    draw_command(p->draw_format, p->draw_tile);
    draw_command(0xf2000000u, p->draw_size);
}

/* Corners are in quarter pixels from the dial's corner. */
typedef struct {
    s16 left, top, right, bottom;
} Box;

static u32 corner(s32 x, s32 y) {
    return ((u32)x & 0xfff) << 12 | ((u32)y & 0xfff);
}

static void draw_box(s32 x, s32 y, Box box, u32 texture_start, u32 step) {
    draw_command(0xe4000000u | corner(x + box.right, y + box.bottom), corner(x + box.left, y + box.top));
    draw_command(0xb4000000u, texture_start);
    draw_command(0xb3000000u, step);
}

#define TRUE_COLOR 0x00180000u
#define PALETTE 0x00500000u
#define DIAL_PARTS 6
static const struct {
    Picture picture;
    Box box;
} dial[DIAL_PARTS] = {
    {{0x80160140u, 0x0700c060u, 0x070ef067u, 0xf5181400u, 0x0000c060u, 0x0009c014u}, {80, 0, 240, 24}},
    {{0x80160508u, 0x07018040u, 0x0738f100u, 0xf5180800u, 0x00018040u, 0x0003c0e0u}, {0, 40, 64, 268}},
    {{0x80161350u, 0x07014050u, 0x073ff080u, 0xf5181000u, 0x00014050u, 0x0007c07cu}, {64, 24, 192, 152}},
    {{0x80162358u, 0x07014050u, 0x073ff080u, 0xf5181000u, 0x00014050u, 0x0007c07cu}, {64, 152, 192, 280}},
    {{0x80163360u, 0x07018050u, 0x073ff100u, 0xf5180800u, 0x00018050u, 0x0003c0fcu}, {192, 24, 256, 280}},
    {{0x80164368u, 0x07018040u, 0x072bf100u, 0xf5180800u, 0x00018040u, 0x0003c0acu}, {256, 44, 320, 220}},
};
static const Picture shift_light =
    {0x801265d0u, 0x07014050u, 0x073ff080u, 0xf5181000u, 0x00014050u, 0x0007c07cu};
static const Picture mph_plate =
    {0x80164ea8u, 0x0700c050u, 0x0706f200u, 0xf5480800u, 0x0000c050u, 0x0007c018u};
static const Picture gear_gate =
    {0x80165028u, 0x07050170u, 0x070bf156u, 0xf5400c00u, 0x00050170u, 0x0017c01cu};
static const Picture needle =
    {0x80164e70u, 0x07048150u, 0x0700f400u, 0xf5400400u, 0x00048150u, 0x0007c004u};

static void draw_dial(s32 x, s32 y) {
    pipe_sync();
    draw_command(0xba000c02u, 0);               /* no texture filter */
    draw_command(0xba001301u, 0);               /* no perspective */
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
    draw_command(0xfa000000u, 0xffffff00u | ((u32)light_level(player) & 0xff));
    draw_command(0xfcff97ffu, 0xfffcfe38u);
    draw_box(x, y, (Box){138, 60, 178, 100}, 0, 0x0ccc0cccu);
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
    draw_command(0xfd100000u, 0x80164f90u);     /* all 256 colours */
    tile_sync();
    draw_command(0xf5000100u, 0x07000000u);
    load_sync();
    draw_command(0xf0000000u, 0x073fc000u);
    pipe_sync();
    load_picture(PALETTE, &mph_plate);
    draw_box(x, y, (Box){212, 184, 300, 212}, 0, FULL_SIZE);
}

static void draw_gear_gate(s32 x, s32 y, s32 gear) {
    scratch = (s16)(gear - 1);
    if ((s16)(gear - 1) >= 4) scratch = TOP_GEAR_PICTURE;
    pipe_sync();
    load_palette(0, 0x801651b0u);
    load_picture(PALETTE, &gear_gate);
    draw_box(x, y, (Box){140, 228, 220, 260}, (u32)(scratch * 768) << 16, FULL_SIZE);
}

static void draw_needle(s32 x, s32 y, f32 revs) {
    pipe_sync();
    draw_command(0xba001301u, 0x00080000u);
    load_palette(0, 0x80164e98u);
    load_picture(PALETTE, &needle);
    work = (f32)((f64)revs * DEGREES_PER_REV - NEEDLE_START);
    func_80075278(matrix_at(matrix_index), (f32)(x * 10 - 1200), (f32)(-y * 10 + 830), 0.0f);
    add_matrix(PUSH_LOAD_MATRIX);
    func_80076024(matrix_at(matrix_index), work, 0.0f, 0.0f, -1.0f);
    add_matrix(MULTIPLY_MATRIX);
    draw_command(LOAD_FOUR_VERTICES, 0x80166f70u);
    draw_square();
    draw_command(0x06000000u, 0x80166ff0u);
}

static void add_character(s32 character) {
    hud_text[scratch] = (s8)character;
    ++scratch;
}

__attribute__((section(".recomp_patch")))
void func_80056318(s32 player_argument, s32 x_argument, s32 y_argument, f32 speed, f32 revs,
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
    func_8004DB08((s32)speed, 3, 0);
    func_8004D468((u32)hud_text, x + 51, y + 38, 0);
    scratch = 0;
    if (gear != 0) {
        add_character(gear + '0');
    } else {
        add_character(' ');
        add_character('N');
    }
    hud_text[scratch] = 0;
    func_8004D468((u32)hud_text, x + 28, y + 58, 0);
}
