#include "display_list.h"

/* Recovered USA menu background, func_8004384C, runtime 0x80042C4C..0x8004422C
 * (ROM 0x4384C..0x44E2C). The menu screen body func_80038D6C calls it first on
 * most screens. It starts the frame's display list, fills the screen with a
 * drifting pattern, and draws a flag that waves on its pole.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define task_index S16_AT(0x8008c184u)
#define TASK_BYTES 0x7a50
#define task_slot (0x800bf1d8u + (u32)((s32)task_index * TASK_BYTES))
#define task_picture U32_AT(0x800c6c20u + (u32)((s32)task_index * TASK_BYTES))
#define task_matrices U32_AT(0x800a2bfcu)
#define task_view S16_AT(0x800a2dbeu)
#define view_matrix (task_matrices + (u32)((s32)task_view * 64) + 192u)
#define perspective_scale U16_AT(0x800a2dbcu)
#define asset_segment U32_AT(0x800a39c8u)
#define SHARED_SEGMENT 0x80344800u

#define fog_near S16_AT(0x800a39c0u)
#define fog_far S16_AT(0x800a39c2u)
#define fog_red U8_AT(0x800a39c4u)
#define fog_green U8_AT(0x800a39c5u)
#define fog_blue U8_AT(0x800a39c6u)
#define cached_light S16_AT(0x800a2fa0u)
#define cached_light_scale F32_AT(0x800a2fa4u)
#define MENU_LIGHTS 0x801ea178u
#define shine_directions (0x801f9a20u + (u32)((s32)task_index * 32))
#define SHINE_X F32_AT(0x8008e31cu)             /* -2.05, where the flag is */
#define SHINE_Y F32_AT(0x8008e320u)             /* -2.35 */

#define pattern_offset F32_AT(0x800a2f8cu)      /* texels, 0 to 256 */
#define WORLD_SCALE_MATRIX 0x800a2cc0u
#define flag_waves S16_AT(0x800a2d0au)

void func_80075500(u32 matrix, u32 perspective, f32 fov, f32 aspect, f32 near, f32 far, f32 scale);
void func_80076338(u32 matrix, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y, f32 at_z,
                   f32 up_x, f32 up_y, f32 up_z);
/* The view matrix, and the light directions for a reflection. */
void func_800767F0(u32 matrix, u32 directions, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y,
                   f32 at_z, f32 up_x, f32 up_y, f32 up_z);
/* A flag of `columns` by `rows` pieces. */
void func_80045BDC(u32 texture, u32 palette, s32 columns, s32 rows, s32 piece_width, s32 piece_height,
                   s32 width, s32 height, s32 step_x, s32 step_y, s32 kind);

static void set_segment(u32 segment, u32 address) {
    draw_command(0xbc000006u | segment << 10, address);
}

static void begin_frame(void) {
    task_matrices = task_slot + 104;
    display_list_cursor = task_matrices + 448;
    matrix_index = (s16)(task_index << 9);
    func_80075500(task_matrices, (u32)&perspective_scale, 40.0f, 1.33333337f, 1.0f, 1000.0f, 20.0f);
    func_80076338(view_matrix, camera_x[1], camera_y[1], camera_z[1], 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f);
    set_segment(0, 0);
    set_segment(1, rsp_address(asset_segment));
    set_segment(2, rsp_address(task_picture));
    set_segment(3, rsp_address(SHARED_SEGMENT));
    draw_command(0xbc00000eu, perspective_scale);
    draw_command(0x06000000u, 0x8011efd8u);
    draw_command(0x06000000u, 0x8011ef98u);
    draw_command(0x06000000u, 0x8011f2a0u);
}

static void set_fog_and_lights(void) {
    const s32 range = fog_far - fog_near;
    draw_command(0xbc000008u, (u32)(128000 / range) << 16 |
                              ((u32)((128000 - fog_near * 256) / range) & 0xffff));
    draw_command(0xf8000000u, (u32)fog_red << 24 | (u32)fog_green << 16 | (u32)fog_blue << 8 | 0xff);
    draw_command(0xbc000002u, 0x80000060u);
    draw_command(0x03860010u, MENU_LIGHTS + 8);
    draw_command(0x03880010u, MENU_LIGHTS + 24);
    draw_command(0x038a0010u, MENU_LIGHTS);
    cached_light = 0;
    cached_light_scale = 1.0f;
    draw_command(0x01030040u, rsp_address(task_matrices));      /* projection */
    draw_command(0x01010040u, rsp_address(view_matrix));
}

static u32 texture_offset(void) {
    return 0xf2000000u | ((u32)(s32)pattern_offset & 0xfff) << 12;
}

static void draw_pattern(void) {
    pattern_offset = (f32)((f64)pattern_offset + 0.5);
    if (256.0f <= pattern_offset) pattern_offset = pattern_offset - 256.0f;
    pipe_sync();
    draw_command(0xba001402u, 0);               /* one cycle */
    draw_command(0xba001301u, 0);               /* no perspective */
    clear_geometry(0x00033205u);
    set_render_mode(0x00552048u);
    set_combine(0xfffcf279u);
    draw_command(0xbb000001u, 0xffffffffu);
    set_palette_mode(0x8000u);
    load_palette(0, 0x80127de0u);
    draw_command(0xfd500000u, 0x801275d8u);
    draw_command(0xf5500000u, 0x07018060u);
    load_sync();
    draw_command(0xf3000000u, 0x073ff200u);
    pipe_sync();
    draw_command(0xf5400800u, 0x00018060u);
    draw_command(0xf2000000u, 0x000fc0fcu);
    draw_command(texture_offset(), 0x00100100u);
    draw_command(0xe45003c0u, 0);
    draw_command(0xb4000000u, 0);
    draw_command(0xb3000000u, 0x00800100u);
    pipe_sync();
    set_two_cycles();
}

static void set_shine(void) {
    func_800767F0(matrix_at(matrix_index), shine_directions, camera_x[1], camera_y[1], camera_z[1],
                  SHINE_X, SHINE_Y, 0.0f, 0.0f, 1.0f, 0.0f);
    draw_command(0x03840010u, shine_directions);
    draw_command(0x03820010u, shine_directions + 16);
    pipe_sync();
    load_palette(0, 0x801f4e60u);
    draw_command(0xfd500000u, 0x801f4c58u);
    draw_command(0xf5500000u, 0x07014050u);
    load_sync();
    draw_command(0xf3000000u, 0x070ff400u);
    pipe_sync();
    draw_command(0xf5400400u, 0x00014050u);
    draw_command(0xf2000000u, 0x0007c07cu);
    draw_command(texture_offset(), 0x00080080u);
    draw_command(0xbb000001u, 0x07c007c0u);
}

static void place(f32 x, f32 y) {
    func_80075278(matrix_at(matrix_index), x, y, 0.0f);
    add_matrix(PUSH_LOAD_MATRIX);
    draw_command(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
    func_80076024(matrix_at(matrix_index), 15.0f, 0.0f, 1.0f, 0.0f);
    add_matrix(MULTIPLY_MATRIX);
    func_80076024(matrix_at(matrix_index), -3.0f, 0.0f, 0.0f, 1.0f);
    add_matrix(MULTIPLY_MATRIX);
    func_80076024(matrix_at(matrix_index), -10.0f, 1.0f, 0.0f, 0.0f);
    add_matrix(MULTIPLY_MATRIX);
}

__attribute__((section(".recomp_patch")))
void func_8004384C(void) {
    begin_frame();
    set_fog_and_lights();
    draw_pattern();
    set_shine();
    place(-2.05f, -2.4f);
    draw_command(0x06000000u, 0x801f5540u);
    place(0.0f, 0.04f);
    flag_waves = 1;
    func_80045BDC(0x801f1bc8u, 0x801f4c30u, 13, 9, 32, 32, 192, 129, 16, 16, 0);
}
