#ifndef LAMBO_GUEST_DISPLAY_LIST_H
#define LAMBO_GUEST_DISPLAY_LIST_H

#include "display_commands.h"
#include "race_world.h"

/* The frame's display list and matrices, filled by the game thread. */
#define matrix_at(index) (SCENE_MATRICES + (u32)((s32)(index) * 64))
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
#define pipe_sync() draw_command(PIPE_SYNC, 0)
#define load_sync() draw_command(LOAD_SYNC, 0)
#define tile_sync() draw_command(TILE_SYNC, 0)
#define draw_square() draw_command(TWO_TRIANGLES | 0x000204, 0x00040600u)
#define clear_geometry(mode) draw_command(CLEAR_GEOMETRY, mode)
#define set_geometry(mode) draw_command(SET_GEOMETRY, mode)
#define set_render_mode(mode) draw_command(SET_RENDER_MODE, mode)
#define set_two_cycles() draw_command(SET_CYCLES, TWO_CYCLES)
#define set_palette_mode(mode) draw_command(SET_PALETTE_MODE, mode)
#define set_combine(color) draw_command(SET_COMBINE | 0xffffff, color)

/* Loads 16 colours into one of the palettes. */
static inline void load_palette(u32 palette, u32 address) {
    draw_command(SET_PICTURE | PIXELS_COLOR_16, address);
    tile_sync();
    draw_command(SET_TILE | (TILE_PALETTES + palette * 16), 0x07000000u);
    load_sync();
    draw_command(LOAD_PALETTE, 0x0703c000u);
    pipe_sync();
}

void make_move_matrix(u32 matrix, f32 x, f32 y, f32 z);                    /* translation */
void make_turn_matrix(u32 matrix, f32 degrees, f32 x, f32 y, f32 z);       /* rotation */

#endif
