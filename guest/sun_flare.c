#include "display_list.h"
#include "extended_gbi.h"
#include "task_slot.h"

/* Recovered USA lens flare, draw_lens_flare, runtime 0x80035C54..0x80036B80
 * (ROM 0x36854..0x37780). Drawn after the world in a one-player race: a row of
 * ten ghosts on the line from the sun through the middle of the view. It reads
 * the finished picture around the sun, and draws nothing if anything covers it.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define GHOSTS 10
#define SAMPLES 4
#define ghost_distance ((const f32 *)0x80089950u)       /* 1 is the sun */
#define ghost_texture ((const u32 *)0x80089978u)
#define ghost_radius ((const s16 *)0x800899a0u)         /* pixels */
#define ghost_color ((const u8 (*)[4])0x800899b4u)
#define sample_offset ((const s16 (*)[2])0x800899dcu)

#define flare_strength F32_AT(0x800a2f9cu)
#define sun_x wall_x                                    /* pixels from the middle */
#define sun_y vector_y
#define ghost_x delta_x
#define ghost_y delta_y
#define radius tangent_x
#define texture_step tangent_y
#define sample_x row
#define sample_y second_index

#define PIXELS_PER_DEGREE F64_AT(0x8008df90u)           /* 2.8444 */
#define STRENGTH_LEFT F64_AT(0x8008df98u)               /* 1.4 */
#define STRENGTH_RIGHT F64_AT(0x8008dfa0u)              /* 1.4 */
#define SAMPLE_MIDDLE_Y F64_AT(0x8008dfa8u)             /* 83 */
#define GHOST_MIDDLE_Y F64_AT(0x8008dfb0u)              /* 83 */
#define HIDDEN_LEFT F64_AT(0x8008dfb8u)                 /* 1.4 */
#define HIDDEN_RIGHT F64_AT(0x8008dfc0u)                /* 1.4 */
#define VIEW_EDGE 155.0f

/* Parts of lambo_get_sun_line. */
#define SUN_LINE_ACROSS 0
#define SUN_LINE_PITCH 1

#define SCREEN_WIDTH 320
#define SKY_BOTTOM 120
#define BRIGHT 216
#define picture ((const u8 *)this_slot->picture)   /* 32 bits a pixel */

static void place_on_line(f32 distance, f64 middle_y, f32 pitch) {
    ghost_y = distance;
    ghost_x = distance;
    ghost_x = (f32)((f64)(ghost_x * sun_x) + (160.0 - (f64)sun_x * 0.5));
    ghost_y = (f32)((f64)(ghost_y * sun_y) + (middle_y - (f64)pitch * 0.5));
}

/* The strength falls off towards the sides of the view. */
static void find_strength(f64 left, f64 right) {
    flare_strength = sun_x / VIEW_EDGE;
    if (flare_strength < 0.0f) flare_strength = (f32)((f64)flare_strength + left);
    else flare_strength = (f32)(right - (f64)flare_strength);
}

/* Four pixels around the sun must all be nearly white. */
static s32 sun_is_clear(void) {
    counter = 0;
    do {
        sample_x = (s16)(sample_offset[counter][0] + (s16)(s32)ghost_x);
        sample_y = (s16)(sample_offset[counter][1] + (s16)(s32)ghost_y);
        if (sample_x < 0 || sample_x > SCREEN_WIDTH || sample_y > SKY_BOTTOM) return 0;
        if (sample_y < 0) sample_y = 8;
        const u8 *const pixel = picture + (u32)((sample_y * SCREEN_WIDTH + sample_x) * 4);
        if (pixel[2] < BRIGHT || pixel[1] < BRIGHT || pixel[0] < BRIGHT) return 0;
        ++counter;
    } while (counter < SAMPLES);
    return 1;
}

static u32 screen_edge(f32 position) {
    const s16 edge = (s16)((s32)(s16)(s32)position << 2);
    return (u32)(edge > 0 ? edge : 0) & 0xfff;
}

/* The part of the ghost beyond the left or top edge, in texture units, as a
 * negative number. */
static s32 cut_off(f32 position) {
    const s16 edge = (s16)((s32)(s16)(s32)position << 2);
    return edge < 0 ? (edge * (s16)(s32)texture_step) >> 7 : 0;
}

static void draw_ghost(f32 pitch) {
    draw_command(SET_PICTURE | PIXELS_COLOR_32, ghost_texture[counter]);
    draw_command(SET_TILE | PIXELS_COLOR_32, 0x07054150u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x073ff080u);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_COLOR_32 | TILE_LINE(8), 0x00054150u);
    draw_command(SET_TILE_SIZE, 0x0007c07cu);
    const u8 *const color = ghost_color[counter];
    const u32 opacity = (u8)(s32)((f32)color[3] * flare_strength);
    draw_command(SET_PRIMITIVE_COLOR, (u32)color[0] << 24 | (u32)color[1] << 16 | (u32)color[2] << 8 | opacity);
    place_on_line(ghost_distance[counter], GHOST_MIDDLE_Y, pitch);
    radius = (f32)ghost_radius[counter];
    texture_step = 32768.0f / radius;
    draw_command(TEXTURED_RECTANGLE | screen_edge(ghost_x + radius) << 12 | screen_edge(ghost_y + radius),
                 screen_edge(ghost_x - radius) << 12 | screen_edge(ghost_y - radius));
    draw_command(RECTANGLE_TEXEL, (u32)-cut_off(ghost_x - radius) << 16 |
                              ((u32)(1024 - cut_off(ghost_y - radius)) & 0xffff));
    const u32 step = (u32)(s32)texture_step & 0xffff;
    draw_command(RECTANGLE_STEP, step << 16 | step);
}

__attribute__((section(".recomp_patch")))
void draw_lens_flare(void) {
    lambo_race_seam(RACE_SEAM_CAMERA_DONE);
    if (lambo_is_sun_hidden()) return;
    sun_x = lambo_get_sun_line(SUN_LINE_ACROSS,
        (f32)((f64)(sun_heading - camera_bearing[now_channel]) * PIXELS_PER_DEGREE));
    const f32 pitch = lambo_get_sun_line(SUN_LINE_PITCH, sky_pitch);
    sun_y = 28.0f + pitch;
    if (!(-VIEW_EDGE < sun_x && sun_x < VIEW_EDGE)) {
        find_strength(HIDDEN_LEFT, HIDDEN_RIGHT);
        if (flare_strength < 0.0f) flare_strength = 0.0f;
        return;
    }
    find_strength(STRENGTH_LEFT, STRENGTH_RIGHT);
    if (1.0f < flare_strength) flare_strength = 1.0f;
    place_on_line(ghost_distance[1], SAMPLE_MIDDLE_Y, pitch);
    if (!sun_is_clear()) return;
    draw_command(TEXTURE_ON, 0xffffffffu);
    pipe_sync();
    clear_geometry(0x00033205u);
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);               /* no perspective */
    set_palette_mode(0);
    set_render_mode(0x00504340u);
    draw_command(SET_COMBINE | 0x1197ff, 0xfffffe38u);
    set_rect_aspect(RECT_ASPECT_STRETCH);       /* the ghosts follow the sun across a wide screen */
    counter = 0;
    do {
        draw_ghost(pitch);
        ++counter;
    } while (counter < GHOSTS);
    set_rect_aspect(RECT_ASPECT_AUTO);
    pipe_sync();
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_ON);     /* perspective */
}
