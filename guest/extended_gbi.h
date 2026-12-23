#ifndef LAMBO_GUEST_EXTENDED_GBI_H
#define LAMBO_GUEST_EXTENDED_GBI_H

#include "display_list.h"

/* The two RT64 extended display-list commands that guest source writes itself.
 * tests/test_extended_gbi.c compares the words with rt64_extended_gbi.h. */

#define EXTENDED_ENABLE_0 0x00525464u
#define EXTENDED_ENABLE_1 0x10000064u
#define EXTENDED_RECT_ASPECT 0x64000033u
#define RECT_ASPECT_AUTO 0u         /* rectangles keep their 4:3 shape */
#define RECT_ASPECT_STRETCH 1u      /* and here fill the wide screen */

#ifdef LAMBO_GUEST_VANILLA
static inline void set_rect_aspect(u32 aspect) { (void)aspect; }
#else
/* RT64 reads extended commands only after the enabling one, and a frame can
 * reach this before anything else has sent it. Sending it again is harmless. */
static inline void set_rect_aspect(u32 aspect) {
    draw_command(EXTENDED_ENABLE_0, EXTENDED_ENABLE_1);
    draw_command(EXTENDED_RECT_ASPECT, aspect);
}
#endif

#endif
