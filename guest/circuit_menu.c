#include "display_list.h"

/* Recovered USA circuit selector, runtime 0x8003DD98..0x8003DE2C
 * (func_8003E998), 0x8003DE34..0x8003DEC8 (func_8003EA34) and
 * 0x8004422C..0x800448DC (func_80044E2C): the two arrows, and the picture of a
 * circuit's map. Evidence and contracts: docs/race-helpers-source.md. */

#define selected_circuit S16_AT(0x800ce6c0u)
#define players S16_AT(0x800ce6a4u)
#define circuit_count() (players >= 3 ? 3 : 6)

#define circuit_map(circuit) U32_AT(0x801265b0u + (u32)((s32)(circuit) * 4))
#define map_alpha S16_AT(0x80098590u)

void func_800751E4(u32 matrix, f32 x, f32 y, f32 z);                    /* scale */

/* Imported courses follow the cartridge's circuits in the selector. The host
 * moves its own selection, and sets the circuit that the step below ends on. */
void lambo_course_step(s32 step);
void lambo_wdc_draw_name(s32 circuit);

__attribute__((section(".recomp_patch")))
void func_8003E998(void) {
    lambo_course_step(-1);
    --selected_circuit;
    if (selected_circuit < 0) selected_circuit = circuit_count() - 1;
}

__attribute__((section(".recomp_patch")))
void func_8003EA34(void) {
    lambo_course_step(1);
    ++selected_circuit;
    if (selected_circuit >= circuit_count()) selected_circuit = 0;
}

/* Draws the map of `circuit`, tilted back and turned by `degrees`. */
__attribute__((section(".recomp_patch")))
void func_80044E2C(s32 circuit, s32 x, s32 y, f32 scale, f32 degrees) {
    lambo_wdc_draw_name(circuit);
    draw_command(0x06000000u, 0x80167130u);
    draw_command(0xb9000002u, 1);
    draw_command(0xf9000000u, 0x20u);
    draw_command(0xfd700000u, circuit_map((s16)circuit));
    draw_command(0xf5700000u, 0x0705c170u);
    load_sync();
    draw_command(0xf3000000u, 0x0763f19au);
    pipe_sync();
    draw_command(0xf5600a00u, 0x0005c170u);
    draw_command(0xf2000000u, 0x0013c13cu);
    draw_command(PUSH_LOAD_MATRIX, rsp_address(0x800a2cc0u));

    func_80075278(matrix_at(matrix_index), (f32)((s16)x * 5 - 800), (f32)((s16)y * -5 + 600), -1000.0f);
    add_matrix(MULTIPLY_MATRIX);
    func_80076024(matrix_at(matrix_index), -50.0f, 1.0f, 0.0f, 0.0f);
    add_matrix(MULTIPLY_MATRIX);
    func_80076024(matrix_at(matrix_index), degrees, 0.0f, 0.0f, 1.0f);
    add_matrix(MULTIPLY_MATRIX);
    func_800751E4(matrix_at(matrix_index), scale, scale, 1.0f);
    add_matrix(MULTIPLY_MATRIX);

    pipe_sync();
    draw_command(0xfa000000u, 0xc4c4ff00u | (map_alpha < 128 ? (u32)map_alpha & 0xff : 128));
    draw_command(LOAD_FOUR_VERTICES, 0x80166fb0u);
    draw_square();
    pipe_sync();
    draw_command(0xba001301u, 0);
    draw_command(0xb9000002u, 0);
}
