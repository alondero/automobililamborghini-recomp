#include "race_world.h"

/* Recovered USA library calls that only touch RAM: two settings of the next video
 * frame, and the 64-bit clock.
 *   func_80073DD0  runtime 0x800731D0  blanks or shows the picture
 *   func_80075C60  runtime 0x80075060  sets the video mode
 *   func_80082F90  runtime 0x80082390  reads the clock
 * Evidence and contracts: docs/device-code-source.md. */

typedef unsigned long long u64;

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
#define clock_cycles (*(u64 *)0x8011eec0u)
#define clock_last_count U32_AT(0x8011eec8u)

u32 func_8007E0E0(void);                        /* interrupts off */
void func_8007E100(u32 enable);                 /* and back */
u32 func_80086520(void);                        /* the cycle counter */

#define SERVICE __attribute__((noinline, section(".recomp_patch")))

/* Only the low byte of `black` counts. */
SERVICE void func_80073DD0(s32 black) {
    const u32 enable = func_8007E0E0();
    if ((u8)black) video_next->changes |= CHANGE_BLACK;
    else video_next->changes &= ~CHANGE_BLACK;
    func_8007E100(enable);
}

/* A new mode starts over: other changes that still wait are forgotten, a black
 * picture included. */
SERVICE void func_80075C60(const VideoMode *mode) {
    const u32 enable = func_8007E0E0();
    video_next->mode = mode;
    video_next->changes = CHANGE_MODE;
    video_next->control = video_next->mode->control;
    func_8007E100(enable);
}

/* In counter units. The counter may wrap once between two retraces. */
SERVICE u64 func_80082F90(void) {
    const u32 enable = func_8007E0E0();
    const u32 since_retrace = func_80086520() - clock_last_count;
    const u64 at_retrace = clock_cycles;
    func_8007E100(enable);
    return at_retrace + since_retrace;
}
