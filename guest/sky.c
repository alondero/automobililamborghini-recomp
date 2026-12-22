#include "display_list.h"
#include "race_seam.h"

/* Recovered USA sky, func_800102D8, runtime 0x8000F6D8..0x800102D4
 * (ROM 0x102D8..0x10ED4). Drawn before the world, once a view: three tiles wide
 * and two high, out of the eight around the horizon that the camera faces.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define EMITTER 0x8000f6d8u
#define TILES 8                         /* around the horizon */
#define ROWS 2
#define TILE_UNITS 128.0f
#define UNITS_PER_DEGREE F64_AT(0x8008d910u)    /* 2.8444: 1024 to a turn */

#define sky_heading F32_AT(0x800a2f8cu)
#define sky_pitch F32_AT(0x800a2f90u)
#define sky_roll F32_AT(0x800a2f98u)            /* degrees */
#define track_header U32_AT(0x80098238u)
#define tile_offset near_x
#define left_tile S16_AT(0x800987a0u)
#define middle_tile S16_AT(0x800987e0u)
#define right_tile S16_AT(0x800987f0u)
#define first_vertex D_800986F8

#define sky_texture(at_row, tile) \
    U32_AT(track_header + 0x254u + (u32)((s32)(at_row) * TILES * 4 + (s32)(tile) * 4))
/* A bit for each tile drawn mirrored. */
#define mirrored_tiles(at_row) \
    U16_AT(0x80089054u + (u32)((s32)race_circuit * ROWS * 2 + (s32)(at_row) * 2))
#define SKY_STATE_LIST 0x8011f418u
#define TILE_VERTICES 0x8011f450u
#define MIRRORED_VERTICES 0x8011f5d0u

void lambo_race_seam(s32 request);

static void place_sky(void) {
    sky_heading = 360.0f - func_80037F5C(camera_forward_z[viewport], camera_forward_x[viewport]);
    if (sky_heading == 360.0f) sky_heading = 0.0f;
    sky_heading = (f32)((f64)sky_heading * UNITS_PER_DEGREE);
    tile_offset = sky_heading;
    while (TILE_UNITS <= tile_offset) tile_offset = tile_offset - TILE_UNITS;
    while (tile_offset < 0.0f) tile_offset = tile_offset + TILE_UNITS;
    func_80076024(matrix_at(matrix_index), sky_roll, 0.0f, 0.0f, 1.0f);
    draw_command(PUSH_LOAD_MATRIX, matrix_physical(matrix_index));
    ++matrix_index;
    func_80075278(matrix_at(matrix_index), -tile_offset, sky_pitch, 0.0f);
    draw_command(MULTIPLY_MATRIX, matrix_physical(matrix_index));
    ++matrix_index;
}

static void draw_tile(s32 tile, s32 column) {
    draw_command(0xfd100000u, sky_texture(counter, tile));
    draw_command(0xf5100000u, 0x07094060u);
    load_sync();
    draw_command(0xf3000000u, 0x077ff080u);
    pipe_sync();
    draw_command(0xf5102000u, 0x00094060u);
    draw_command(0xf2000000u, 0x000fc07cu);
    const u32 vertices = mirrored_tiles(counter) & (1u << tile) ? MIRRORED_VERTICES : TILE_VERTICES;
    draw_command(LOAD_FOUR_VERTICES + (u32)column * 0x00080000u,
                 vertices + (u32)((first_vertex + column * 4) * 16));
    draw_command(0xb1000204u + (u32)column * 0x00080808u, 0x00040600u + (u32)column * 0x00080808u);
}

__attribute__((section(".recomp_patch")))
void func_800102D8(void) {
    lambo_emitter_begin(EMITTER);
    place_sky();
    draw_command(0x06000000u, SKY_STATE_LIST);
    lambo_race_seam(RACE_SEAM_SKY_BEGIN);
    middle_tile = (s16)(s32)((f64)sky_heading * (1.0 / 128.0));
    left_tile = (s16)(middle_tile - 1);
    if (left_tile < 0) left_tile = TILES - 1;
    right_tile = (s16)(middle_tile + 1);
    if (right_tile >= TILES) right_tile = 0;
    first_vertex = 0;
    counter = 0;
    do {
        draw_tile(left_tile, 0);
        draw_tile(middle_tile, 1);
        draw_tile(right_tile, 2);
        first_vertex = (s16)(first_vertex + 12);
        ++counter;
    } while (counter < ROWS);
    lambo_race_seam(RACE_SEAM_SKY_END);
    pipe_sync();
    set_palette_mode(0x8000u);
    lambo_emitter_end(EMITTER);
}
