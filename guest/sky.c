#include "display_list.h"

/* Recovered USA sky, draw_sky, runtime 0x8000F6D8..0x800102D4
 * (ROM 0x102D8..0x10ED4). Drawn before the world, once a view: three tiles wide
 * and two high, out of the eight around the horizon that the camera faces.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define EMITTER 0x8000f6d8u
#define TILE_UNITS 128.0f
#define UNITS_PER_DEGREE F64_AT(0x8008d910u)    /* 2.8444: 1024 to a turn */

#define tile_offset near_x
#define left_tile corner_a
#define middle_tile corner_b
#define right_tile corner_c
#define first_vertex second_index

/* A bit for each tile drawn mirrored. */
#define mirrored_tiles(at_row) \
    U16_AT(0x80089054u + (u32)((s32)race_circuit * SKY_ROWS * 2 + (s32)(at_row) * 2))
#define SKY_STATE_LIST 0x8011f418u
#define TILE_VERTICES 0x8011f450u
#define MIRRORED_VERTICES 0x8011f5d0u

static void place_sky(void) {
    sky_heading = 360.0f - direction_degrees(camera_forward_z[viewport], camera_forward_x[viewport]);
    if (sky_heading == 360.0f) sky_heading = 0.0f;
    sky_heading = (f32)((f64)sky_heading * UNITS_PER_DEGREE);
    tile_offset = sky_heading;
    while (TILE_UNITS <= tile_offset) tile_offset = tile_offset - TILE_UNITS;
    while (tile_offset < 0.0f) tile_offset = tile_offset + TILE_UNITS;
    make_turn_matrix(matrix_at(matrix_index), sky_roll, 0.0f, 0.0f, 1.0f);
    draw_command(PUSH_LOAD_MATRIX, matrix_physical(matrix_index));
    ++matrix_index;
    make_move_matrix(matrix_at(matrix_index), -tile_offset, sky_pitch, 0.0f);
    draw_command(MULTIPLY_MATRIX, matrix_physical(matrix_index));
    ++matrix_index;
}

static void draw_tile(s32 tile, s32 column) {
    draw_command(SET_PICTURE | PIXELS_COLOR_16, track_header->sky_textures[counter][tile]);
    draw_command(SET_TILE | PIXELS_COLOR_16, 0x07094060u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x077ff080u);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_COLOR_16 | TILE_LINE(16), 0x00094060u);
    draw_command(SET_TILE_SIZE, 0x000fc07cu);
    const u32 vertices = mirrored_tiles(counter) & (1u << tile) ? MIRRORED_VERTICES : TILE_VERTICES;
    draw_command(LOAD_FOUR_VERTICES + (u32)column * 0x00080000u,
                 vertices + (u32)((first_vertex + column * 4) * 16));
    draw_command(TWO_TRIANGLES | 0x000204 + (u32)column * 0x00080808u, 0x00040600u + (u32)column * 0x00080808u);
}

__attribute__((section(".recomp_patch")))
void draw_sky(void) {
    lambo_emitter_begin(EMITTER);
    place_sky();
    draw_command(RUN_LIST, SKY_STATE_LIST);
    lambo_race_seam(RACE_SEAM_SKY_BEGIN);
    middle_tile = (s16)(s32)((f64)sky_heading * (1.0 / 128.0));
    left_tile = (s16)(middle_tile - 1);
    if (left_tile < 0) left_tile = SKY_TILES - 1;
    right_tile = (s16)(middle_tile + 1);
    if (right_tile >= SKY_TILES) right_tile = 0;
    first_vertex = 0;
    counter = 0;
    do {
        draw_tile(left_tile, 0);
        draw_tile(middle_tile, 1);
        draw_tile(right_tile, 2);
        first_vertex = (s16)(first_vertex + 12);
        ++counter;
    } while (counter < SKY_ROWS);
    lambo_race_seam(RACE_SEAM_SKY_END);
    pipe_sync();
    set_palette_mode(0x8000u);
    lambo_emitter_end(EMITTER);
}
