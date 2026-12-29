#include "race_world.h"

/* Recovered USA library calls that only touch RAM: two settings of the next video
 * frame, and the 64-bit clock.
 *   blank_picture  runtime 0x800731D0  blanks or shows the picture
 *   set_video_mode  runtime 0x80075060  sets the video mode
 *   read_clock  runtime 0x80082390  reads the clock
 * Evidence and contracts: docs/device-code-source.md. */

/* Register values of one video mode; only the second word matters here. */
typedef struct {
    u32 type;
    u32 control;
} VideoMode;

/* What the next retrace will show. The video thread owns the rest of it. */
typedef struct {
    u16 changes;
    u16 retraces;
    u32 framebuffer;
    const VideoMode *mode;
    u32 control;
} VideoState;
#define video_next (*(VideoState **)0x8008d1a4u)
enum { CHANGE_MODE = 0x01, CHANGE_BLACK = 0x20 };

/* The processor's cycle counter has 32 bits. The video thread adds what has
 * passed to the clock at each retrace and notes the counter. */

u32 disable_interrupts(void);                        /* interrupts off */
void restore_interrupts(u32 enable);                 /* and back */
u32 read_cycle_counter(void);                        /* the cycle counter */

#define SERVICE __attribute__((noinline, section(".recomp_patch")))

/* Only the low byte of `black` counts. */
SERVICE void blank_picture(s32 black) {
    const u32 enable = disable_interrupts();
    if ((u8)black) video_next->changes |= CHANGE_BLACK;
    else video_next->changes &= ~CHANGE_BLACK;
    restore_interrupts(enable);
}

/* A new mode starts over: other changes that still wait are forgotten, a black
 * picture included. */
SERVICE void set_video_mode(const VideoMode *mode) {
    const u32 enable = disable_interrupts();
    video_next->mode = mode;
    video_next->changes = CHANGE_MODE;
    video_next->control = video_next->mode->control;
    restore_interrupts(enable);
}

/* In counter units. The counter may wrap once between two retraces. */
SERVICE u64 read_clock(void) {
    const u32 enable = disable_interrupts();
    const u32 since_retrace = read_cycle_counter() - clock_last_count;
    const u64 at_retrace = clock_cycles;
    restore_interrupts(enable);
    return at_retrace + since_retrace;
}
