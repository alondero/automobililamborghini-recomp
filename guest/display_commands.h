#ifndef LAMBO_GUEST_DISPLAY_COMMANDS_H
#define LAMBO_GUEST_DISPLAY_COMMANDS_H

#include "types.h"

/* Names for the first word of each display-list command that the game's own
 * code writes, and for the display lists and matrices it runs again and again.
 * The graphics program is F3DEX, so the values are those of its public
 * interface. A name in capitals here is one whole word, or the part of a word
 * that never changes; OR the operands into it. */

/* Matrices. The second word is an address the RSP can use. */
#define LOAD_PROJECTION 0x01030040u
#define MULTIPLY_PROJECTION 0x01010040u
#define PUSH_LOAD_MATRIX 0x01020040u
#define PUSH_MATRIX 0x01040040u                 /* and multiply */
#define MULTIPLY_MATRIX 0x01000040u
#define POP_MATRIX 0xbd000000u

/* Lights and the two directions of a reflection. */
#define LOAD_REFLECTION_X 0x03840010u
#define LOAD_REFLECTION_Y 0x03820010u
#define LOAD_LIGHT_1 0x03860010u
#define LOAD_LIGHT_2 0x03880010u
#define LOAD_LIGHT_3 0x038a0010u                /* the last one loaded is the ambient light */
#define SET_LIGHT_COUNT 0xbc000002u
#define ONE_LIGHT 0x80000040u                   /* and the ambient light */
#define TWO_LIGHTS 0x80000060u

/* Lists, vertices and triangles. */
#define RUN_LIST 0x06000000u
#define END_LIST 0xb8000000u
#define LOAD_FOUR_VERTICES 0x0400103fu
#define TWO_TRIANGLES 0xb1000000u
#define CLEAR_GEOMETRY 0xb6000000u
#define SET_GEOMETRY 0xb7000000u
#define TEXTURE_OFF 0xbb000000u
#define TEXTURE_ON 0xbb000001u                  /* second word: scale across and down */
#define SET_SEGMENT(segment) (0xbc000006u | (u32)(segment) << 10)
#define SEGMENT_NONE 0                          /* plain addresses */
#define SEGMENT_ASSETS 1
#define SEGMENT_PICTURE 2                       /* the frame buffer */
#define SEGMENT_DEPTH 3                         /* the depth buffer */
#define SET_FOG_RANGE 0xbc000008u
#define SET_PERSPECTIVE_SCALE 0xbc00000eu

/* Drawing modes. */
#define SET_ALPHA_COMPARE 0xb9000002u
#define SET_RENDER_MODE 0xb900031du
#define SET_TEXTURE_FILTER 0xba000c02u
#define FILTER_NONE 0u
#define FILTER_SMOOTH 0x2000u
#define SET_PALETTE_MODE 0xba000e02u
#define PALETTE_NONE 0u
#define PALETTE_COLORS 0x8000u                  /* 16-bit colours */
#define SET_PERSPECTIVE_TEXTURE 0xba001301u
#define PERSPECTIVE_OFF 0u
#define PERSPECTIVE_ON 0x00080000u
#define SET_CYCLES 0xba001402u
#define ONE_CYCLE 0u
#define TWO_CYCLES 0x00100000u
#define SET_COMBINE 0xfc000000u
#define SET_FILL_COLOR 0xf7000000u
#define SET_FOG_COLOR 0xf8000000u
#define SET_BLEND_COLOR 0xf9000000u
#define SET_PRIMITIVE_COLOR 0xfa000000u

/* Pictures and texture memory. */
#define SET_PICTURE 0xfd000000u
#define SET_TILE 0xf5000000u
#define SET_TILE_SIZE 0xf2000000u
#define LOAD_BLOCK 0xf3000000u
#define LOAD_TILE 0xf4000000u
#define LOAD_PALETTE 0xf0000000u
/* Pixel formats of SET_PICTURE and SET_TILE. */
#define PIXELS_COLOR_16 0x00100000u
#define PIXELS_COLOR_32 0x00180000u
#define PIXELS_PALETTE_4 0x00400000u            /* 16 colours */
#define PIXELS_PALETTE_8 0x00480000u            /* 256 colours */
#define PIXELS_PALETTE_16 0x00500000u           /* loads 4-bit pixels four at a time */
#define PIXELS_GRAY_ALPHA_8 0x00680000u         /* four bits each */
#define PIXELS_GRAY_ALPHA_4 0x00600000u
#define PIXELS_GRAY_ALPHA_16 0x00700000u
#define TILE_LINE(words) ((u32)(words) << 9)    /* 64-bit words in a row */
#define TILE_PALETTES 0x100u                    /* the upper half of texture memory */

/* Rectangles. Two more commands follow a textured one. */
#define TEXTURED_RECTANGLE 0xe4000000u
#define TEXTURED_RECTANGLE_TURNED 0xe5000000u   /* picture columns run down the screen */
#define RECTANGLE_TEXEL 0xb4000000u             /* first texel, in 32nds */
#define RECTANGLE_STEP 0xb3000000u              /* texels per pixel, in 1024ths */
#define ONE_TEXEL_PER_PIXEL 0x04000400u
#define FILL_RECTANGLE 0xf6000000u

/* Waits. */
#define LOAD_SYNC 0xe6000000u
#define PIPE_SYNC 0xe7000000u
#define TILE_SYNC 0xe8000000u
#define FULL_SYNC 0xe9000000u

/* Display lists in the ROM's shared assets. */
#define LIST_PLAIN_MODES 0x8011ef98u            /* two cycles; no depth, light or fog */
#define LIST_VIEW_FULL 0x8011efd8u              /* viewport and clipping of the whole screen */
#define LIST_VIEW_TOP 0x8011eff8u
#define LIST_VIEW_BOTTOM 0x8011f010u
#define LIST_VIEW_TOP_PIT 0x8011f028u           /* the left 200 pixels of the top half */
#define LIST_VIEW_BOTTOM_PIT 0x8011f040u
#define LIST_VIEW_LEFT 0x8011f058u
#define LIST_VIEW_RIGHT 0x8011f070u
#define quarter_view_lists U32S(0x8011f0e8u)    /* by viewport, from 1 */
#define LIST_FILL_SCREEN 0x8011f100u            /* with the fill colour */
#define LIST_BLACKEN_TOP 0x8011f130u            /* from pixel 100 to the right edge */
#define LIST_BLACKEN_BOTTOM 0x8011f178u
#define LIST_BLACKEN_LAST_QUARTER 0x8011f1c0u
#define LIST_CLEAR_DEPTH 0x8011f208u
#define LIST_SCENE_MODES 0x8011f2a0u            /* draw into the frame buffer in perspective */
#define LIST_SMALL_FONT 0x80166ff0u             /* selects the small font */
#define LIST_PAK_FONT 0x80167090u               /* the small font of the Controller Pak screens */
#define LIST_MAP_MODES 0x80167130u              /* for the outline of a circuit */
#define SQUARE_VERTICES 0x80166fb0u             /* the square that carries a circuit's outline */

/* The RSP takes an address with the top bit removed. */
#define rsp_address(address) ((u32)(address) - 0x80000000u)

/* Matrices made once, at the start. */
#define IDENTITY_MATRIX 0x800a2c00u
#define SCREEN_MATRIX 0x800a2c40u               /* 2D drawing: ten units to a pixel */
#define FIRST_FRAME_MATRIX 0x800a2c80u          /* perspective; only made */
#define WORLD_SCALE_MATRIX 0x800a2cc0u          /* one hundredth */

#define DEPTH_BUFFER 0x80344800u

/* Pictures that several sources draw, with 16 colours each. */
#define CLOUD_PICTURE 0x801275d8u               /* 64 by 64; behind the menus, and on their cars */
#define CLOUD_PALETTE 0x80127de0u
#define GEAR_GATE 0x80165028u                   /* four shift gates, one above the other */
#define GEAR_GATE_PALETTE 0x801651b0u

#endif
