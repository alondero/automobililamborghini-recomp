#include "display_list.h"
#include "task_slot.h"

/* Recovered USA menu background, draw_menu_background, runtime 0x80042C4C..0x8004422C
 * (ROM 0x4384C..0x44E2C). The menu screen body draw_menu_screens calls it first on
 * most screens. It starts the frame's display list, fills the screen with a
 * drifting pattern, and draws a flag that waves on its pole.
 * Evidence and contracts: docs/race-helpers-source.md. */


/* Pictures, lists and vertices in the menu data. */
#define SHINE_PICTURE 0x801f4c58u
#define SHINE_PALETTE 0x801f4e60u
#define LIST_SHINING_MODEL 0x801f5540u
#define FLAG_PICTURE 0x801f1bc8u
#define FLAG_PALETTE 0x801f4c30u
#define MENU_LIGHTS 0x801ea178u
#define shine_directions (0x801f9a20u + (u32)((s32)task_index * 32))
#define SHINE_X F32_AT(0x8008e31cu)             /* -2.05, where the flag is */
#define SHINE_Y F32_AT(0x8008e320u)             /* -2.35 */

#define pattern_offset sky_heading              /* texels, 0 to 256 */

void make_perspective_matrix(u32 matrix, u32 perspective, f32 fov, f32 aspect, f32 near, f32 far, f32 scale);
void make_view_matrix(u32 matrix, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y, f32 at_z,
                   f32 up_x, f32 up_y, f32 up_z);
/* The view matrix, and the light directions for a reflection. */
void make_lit_view_matrix(u32 matrix, u32 directions, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y,
                   f32 at_z, f32 up_x, f32 up_y, f32 up_z);
/* A flag of `columns` by `rows` pieces. */
void draw_waving_cloth(u32 texture, u32 palette, s32 columns, s32 rows, s32 piece_width, s32 piece_height,
                   s32 width, s32 height, s32 step_x, s32 step_y, s32 kind);

static void begin_frame(f32 eye_x, f32 eye_y, f32 eye_z) {
    task_matrices = (u32)this_slot->matrices;
    display_list_cursor = task_matrices + sizeof this_slot->matrices;
    matrix_index = (s16)(task_index << 9);
    make_perspective_matrix(task_matrices, (u32)&perspective_scale, 40.0f, 1.33333337f, 1.0f, 1000.0f, 20.0f);
    make_view_matrix(this_view_matrix, eye_x, eye_y, eye_z, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f);
    draw_command(SET_SEGMENT(SEGMENT_NONE), 0);
    draw_command(SET_SEGMENT(SEGMENT_ASSETS), rsp_address(asset_segment));
    draw_command(SET_SEGMENT(SEGMENT_PICTURE), rsp_address(this_slot->picture));
    draw_command(SET_SEGMENT(SEGMENT_DEPTH), rsp_address(DEPTH_BUFFER));
    draw_command(SET_PERSPECTIVE_SCALE, perspective_scale);
    draw_command(RUN_LIST, LIST_VIEW_FULL);
    draw_command(RUN_LIST, LIST_PLAIN_MODES);
    draw_command(RUN_LIST, LIST_SCENE_MODES);
}

static void set_fog_and_lights(void) {
    const s32 range = fog_far - fog_near;
    draw_command(SET_FOG_RANGE, (u32)(128000 / range) << 16 |
                              ((u32)((128000 - fog_near * 256) / range) & 0xffff));
    draw_command(SET_FOG_COLOR, (u32)fog_red << 24 | (u32)fog_green << 16 | (u32)fog_blue << 8 | 0xff);
    draw_command(SET_LIGHT_COUNT, TWO_LIGHTS);
    draw_command(LOAD_LIGHT_1, MENU_LIGHTS + 8);
    draw_command(LOAD_LIGHT_2, MENU_LIGHTS + 24);
    draw_command(LOAD_LIGHT_3, MENU_LIGHTS);
    cached_light = 0;
    cached_light_scale = 1.0f;
    draw_command(LOAD_PROJECTION, rsp_address(task_matrices));      /* projection */
    draw_command(MULTIPLY_PROJECTION, rsp_address(this_view_matrix));
}

static u32 texture_offset(void) {
    return SET_TILE_SIZE | ((u32)(s32)pattern_offset & 0xfff) << 12;
}

static void draw_pattern(void) {
    pattern_offset = (f32)((f64)pattern_offset + 0.5);
    if (256.0f <= pattern_offset) pattern_offset = pattern_offset - 256.0f;
    pipe_sync();
    draw_command(SET_CYCLES, ONE_CYCLE);               /* one cycle */
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);               /* no perspective */
    clear_geometry(0x00033205u);
    set_render_mode(0x00552048u);
    set_combine(0xfffcf279u);
    draw_command(TEXTURE_ON, 0xffffffffu);
    set_palette_mode(0x8000u);
    load_palette(0, CLOUD_PALETTE);
    draw_command(SET_PICTURE | PIXELS_PALETTE_16, CLOUD_PICTURE);
    draw_command(SET_TILE | PIXELS_PALETTE_16, 0x07018060u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x073ff200u);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(4), 0x00018060u);
    draw_command(SET_TILE_SIZE, 0x000fc0fcu);
    draw_command(texture_offset(), 0x00100100u);
    draw_command(TEXTURED_RECTANGLE | 0x5003c0, 0);
    draw_command(RECTANGLE_TEXEL, 0);
    draw_command(RECTANGLE_STEP, 0x00800100u);
    pipe_sync();
    set_two_cycles();
}

static void set_shine(void) {
    make_lit_view_matrix(matrix_at(matrix_index), shine_directions, camera_x[1], camera_y[1], camera_z[1],
                  SHINE_X, SHINE_Y, 0.0f, 0.0f, 1.0f, 0.0f);
    draw_command(LOAD_REFLECTION_X, shine_directions);
    draw_command(LOAD_REFLECTION_Y, shine_directions + 16);
    pipe_sync();
    load_palette(0, SHINE_PALETTE);
    draw_command(SET_PICTURE | PIXELS_PALETTE_16, SHINE_PICTURE);
    draw_command(SET_TILE | PIXELS_PALETTE_16, 0x07014050u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x070ff400u);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(2), 0x00014050u);
    draw_command(SET_TILE_SIZE, 0x0007c07cu);
    draw_command(texture_offset(), 0x00080080u);
    draw_command(TEXTURE_ON, 0x07c007c0u);
}

static void place(f32 x, f32 y) {
    make_move_matrix(matrix_at(matrix_index), x, y, 0.0f);
    add_matrix(PUSH_LOAD_MATRIX);
    draw_command(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
    make_turn_matrix(matrix_at(matrix_index), 15.0f, 0.0f, 1.0f, 0.0f);
    add_matrix(MULTIPLY_MATRIX);
    make_turn_matrix(matrix_at(matrix_index), -3.0f, 0.0f, 0.0f, 1.0f);
    add_matrix(MULTIPLY_MATRIX);
    make_turn_matrix(matrix_at(matrix_index), -10.0f, 1.0f, 0.0f, 0.0f);
    add_matrix(MULTIPLY_MATRIX);
}

/* A camera that looks at the middle of the scene, and the menu's light. */
void begin_menu_frame(f32 eye_x, f32 eye_y, f32 eye_z) {
    begin_frame(eye_x, eye_y, eye_z);
    set_fog_and_lights();
}

__attribute__((section(".recomp_patch")))
void draw_menu_background(void) {
    begin_menu_frame(camera_x[1], camera_y[1], camera_z[1]);
    draw_pattern();
    set_shine();
    place(-2.05f, -2.4f);
    draw_command(RUN_LIST, LIST_SHINING_MODEL);
    place(0.0f, 0.04f);
    cloth_waves = 1;
    draw_waving_cloth(FLAG_PICTURE, FLAG_PALETTE, 13, 9, 32, 32, 192, 129, 16, 16, 0);
}
