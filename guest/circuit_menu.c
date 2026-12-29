#include "display_list.h"

/* Recovered USA circuit selector, runtime 0x8003DD98..0x8003DE2C
 * (previous_circuit_button), 0x8003DE34..0x8003DEC8 (next_circuit_button) and
 * 0x8004422C..0x800448DC (draw_circuit_map): the two arrows, and the picture of a
 * circuit's map. Evidence and contracts: docs/race-helpers-source.md. */

#define selected_circuit chosen_circuit[0]
#define circuit_count() (player_count >= 3 ? 3 : 6)

#define circuit_map(circuit) U32_AT(0x801265b0u + (u32)((s32)(circuit) * 4))
#define map_alpha S16_AT(0x80098590u)

void make_scale_matrix(u32 matrix, f32 x, f32 y, f32 z);                    /* scale */

/* Imported courses follow the cartridge's circuits in the selector. The host
 * moves its own selection, and sets the circuit that the step below ends on. */

__attribute__((section(".recomp_patch")))
void previous_circuit_button(void) {
    lambo_course_step(-1);
    --selected_circuit;
    if (selected_circuit < 0) selected_circuit = circuit_count() - 1;
}

__attribute__((section(".recomp_patch")))
void next_circuit_button(void) {
    lambo_course_step(1);
    ++selected_circuit;
    if (selected_circuit >= circuit_count()) selected_circuit = 0;
}

/* Draws the map of `circuit`, tilted back and turned by `degrees`. */
__attribute__((section(".recomp_patch")))
void draw_circuit_map(s32 circuit, s32 x, s32 y, f32 scale, f32 degrees) {
    lambo_wdc_draw_name(circuit);
    draw_command(RUN_LIST, LIST_MAP_MODES);
    draw_command(SET_ALPHA_COMPARE, 1);
    draw_command(SET_BLEND_COLOR, 0x20u);
    draw_command(SET_PICTURE | PIXELS_GRAY_ALPHA_16, circuit_map((s16)circuit));
    draw_command(SET_TILE | PIXELS_GRAY_ALPHA_16, 0x0705c170u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x0763f19au);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_GRAY_ALPHA_4 | TILE_LINE(5), 0x0005c170u);
    draw_command(SET_TILE_SIZE, 0x0013c13cu);
    draw_command(PUSH_LOAD_MATRIX, rsp_address(WORLD_SCALE_MATRIX));

    make_move_matrix(matrix_at(matrix_index), (f32)((s16)x * 5 - 800), (f32)((s16)y * -5 + 600), -1000.0f);
    add_matrix(MULTIPLY_MATRIX);
    make_turn_matrix(matrix_at(matrix_index), -50.0f, 1.0f, 0.0f, 0.0f);
    add_matrix(MULTIPLY_MATRIX);
    make_turn_matrix(matrix_at(matrix_index), degrees, 0.0f, 0.0f, 1.0f);
    add_matrix(MULTIPLY_MATRIX);
    make_scale_matrix(matrix_at(matrix_index), scale, scale, 1.0f);
    add_matrix(MULTIPLY_MATRIX);

    pipe_sync();
    draw_command(SET_PRIMITIVE_COLOR, 0xc4c4ff00u | (map_alpha < 128 ? (u32)map_alpha & 0xff : 128));
    draw_command(LOAD_FOUR_VERTICES, SQUARE_VERTICES);
    draw_square();
    pipe_sync();
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);
    draw_command(SET_ALPHA_COMPARE, 0);
}
