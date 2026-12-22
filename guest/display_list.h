#ifndef LAMBO_GUEST_DISPLAY_LIST_H
#define LAMBO_GUEST_DISPLAY_LIST_H

#include "race_world.h"

/* The frame's display list and matrices, filled by the game thread. The RSP
 * takes an address with the top bit removed. */
#define display_list_cursor U32_AT(0x800a39ccu)
#define matrix_index S16_AT(0x800986b8u)
#define matrix_at(index) (0x800a6738u + (u32)((s32)(index) * 64))
#define rsp_address(address) ((u32)(address) - 0x80000000u)
#define matrix_physical(index) rsp_address(matrix_at(index))

static inline void draw_command(u32 first, u32 second) {
    u32 *const command = (u32 *)display_list_cursor;
    display_list_cursor = (u32)(command + 2);
    command[0] = first;
    command[1] = second;
}

/* Sends the matrix that was just built at the cursor. */
static inline void add_matrix(u32 command) {
    draw_command(command, matrix_physical(matrix_index));
    ++matrix_index;
}

/* Commands with one form. */
#define PUSH_MATRIX 0x01040040u                 /* and multiply */
#define PUSH_LOAD_MATRIX 0x01020040u
#define MULTIPLY_MATRIX 0x01000040u
#define LOAD_FOUR_VERTICES 0x0400103fu
#define pipe_sync() draw_command(0xe7000000u, 0)
#define load_sync() draw_command(0xe6000000u, 0)
#define tile_sync() draw_command(0xe8000000u, 0)
#define draw_square() draw_command(0xb1000204u, 0x00040600u)
#define clear_geometry(mode) draw_command(0xb6000000u, mode)
#define set_geometry(mode) draw_command(0xb7000000u, mode)
#define set_render_mode(mode) draw_command(0xb900031du, mode)
#define set_two_cycles() draw_command(0xba001402u, 0x00100000u)
#define set_palette_mode(mode) draw_command(0xba000e02u, mode)
#define set_combine(color) draw_command(0xfcffffffu, color)

/* Loads 16 colours into one of the palettes. */
static inline void load_palette(u32 palette, u32 address) {
    draw_command(0xfd100000u, address);
    tile_sync();
    draw_command(0xf5000100u + palette * 16, 0x07000000u);
    load_sync();
    draw_command(0xf0000000u, 0x0703c000u);
    pipe_sync();
}

void func_80075278(u32 matrix, f32 x, f32 y, f32 z);                    /* translation */
void func_80076024(u32 matrix, f32 degrees, f32 x, f32 y, f32 z);       /* rotation */

/* Host seams around the display list of one emitter, named by its USA entry. */
void lambo_emitter_begin(u32 entry);
void lambo_emitter_end(u32 entry);

#endif
