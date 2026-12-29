#include "device_io.h"

/* Video output.
 *   __osViInit      runtime 0x8007D520  black screen in the console's own mode
 *   osViSetEvent    runtime 0x8007E470  names the queue that hears of retraces
 *   show_next_frame   runtime 0x80085010  at each retrace: shows the next frame
 * Evidence: docs/system-library-source.md. The host shows the frames itself, so
 * the game does not use this copy. guest/device_managers.c has the video thread
 * and the functions that only read or set these records. */

#define VI_CONTROL REGISTER(0xa4400000u)
#define VI_ORIGIN REGISTER(0xa4400004u)
#define VI_WIDTH REGISTER(0xa4400008u)
#define VI_INTERRUPT_LINE REGISTER(0xa440000cu)
#define VI_LINE REGISTER(0xa4400010u)           /* being drawn; bit 0 is the field */
#define VI_BURST REGISTER(0xa4400014u)
#define VI_LINES REGISTER(0xa4400018u)
#define VI_LINE_LENGTH REGISTER(0xa440001cu)
#define VI_LEAP REGISTER(0xa4400020u)
#define VI_COLUMNS REGISTER(0xa4400024u)
#define VI_ROWS REGISTER(0xa4400028u)
#define VI_BURST_ROWS REGISTER(0xa440002cu)
#define VI_X_SCALE REGISTER(0xa4400030u)
#define VI_Y_SCALE REGISTER(0xa4400034u)
#define BLANKING_LINES 10u
#define SCALE_BITS 0xfffu

/* One television mode: register values, five of them for each field. */
typedef struct {
    u32 origin;                 /* added to the frame buffer address */
    u32 y_scale;
    u32 rows, burst_rows, interrupt_line;
} VideoField;
typedef struct {
    u32 type;
    u32 control, width, burst, lines, line_length, leap, columns, x_scale;
    u32 unknown_24;
    VideoField fields[2];
} VideoMode;
_Static_assert(sizeof(VideoMode) == 0x50, "mode layout");

/* What one frame shows, and which parts of it differ from the mode. */
typedef struct {
    u16 changes;
    u16 retraces;               /* between two messages */
    u32 framebuffer;
    const VideoMode *mode;
    u32 control;
    MessageQueue *queue;        /* 10 or 0 */
    u32 message;
    u32 unknown_18[2];
    u32 x_scale;                /* 20 */
    f32 y_factor;
    u16 row;                    /* 28 for SINGLE_ROW */
    u32 y_scale;                /* 2C */
} VideoState;
_Static_assert(sizeof(VideoState) == 0x30, "state layout");
enum {
    OWN_X_SCALE = 0x02, OWN_Y_FACTOR = 0x04, BLACK = 0x20,
    REPEAT_ROW = 0x40,          /* the frame buffer's first row fills the screen */
    SINGLE_ROW = 0x80,          /* the same with the scale register's offset set */
};

#define states ((VideoState *)0x8008d140u)
#define shown (*(VideoState **)0x8008d1a0u)
#define next (*(VideoState **)0x8008d1a4u)
#define television_type (*(const u32 *)0x80000300u)
enum { TELEVISION_PAL = 0, TELEVISION_NTSC = 1, TELEVISION_MPAL = 2 };
#define MODE_PAL ((const VideoMode *)0x8008d4e0u)
#define MODE_MPAL ((const VideoMode *)0x8008d530u)
#define MODE_NTSC ((const VideoMode *)0x8008d580u)
#define RAM_START 0x80000000u

void show_next_frame(void);

void __osViInit(void) {
    clear_memory(states, 2 * sizeof(VideoState));
    shown = &states[0];
    next = &states[1];
    next->retraces = 1;
    shown->retraces = 1;
    next->framebuffer = RAM_START;
    shown->framebuffer = RAM_START;
    if (television_type == TELEVISION_PAL) next->mode = MODE_PAL;
    else if (television_type == TELEVISION_MPAL) next->mode = MODE_MPAL;
    else next->mode = MODE_NTSC;
    next->changes = BLACK;
    next->control = next->mode->control;
    while (VI_LINE > BLANKING_LINES) {}
    VI_CONTROL = 0;
    show_next_frame();
}

void osViSetEvent(MessageQueue *queue, u32 message, u32 retraces) {
    const u32 enable = disable_interrupts();
    next->queue = queue;
    next->message = message;
    next->retraces = (u16)retraces;
    restore_interrupts(enable);
}

void show_next_frame(void) {
    VideoState *const state = next;
    const u32 field = VI_LINE & 1;
    const VideoMode *const mode = state->mode;
    const VideoField *const lines = &mode->fields[field];
    u32 origin = physical_address_of(state->framebuffer) + lines->origin;

    if (state->changes & OWN_X_SCALE) state->x_scale |= mode->x_scale & ~SCALE_BITS;
    else state->x_scale = mode->x_scale;

    if (state->changes & OWN_Y_FACTOR) {
        const f32 scale = state->y_factor * (f32)(s32)(lines->y_scale & SCALE_BITS);
        const u32 control = float_control();
        state->y_scale = float_to_unsigned(scale);
        set_float_control(control);
        state->y_scale |= lines->y_scale & ~SCALE_BITS;
    } else {
        state->y_scale = lines->y_scale;
    }

    const u32 columns = state->changes & BLACK ? 0 : mode->columns;
    if (state->changes & REPEAT_ROW) {
        state->y_scale = 0;
        origin = physical_address_of(state->framebuffer);
    }
    if (state->changes & SINGLE_ROW) {
        state->y_scale = ((u32)state->row << 16) & 0x03ff0000u;
        origin = physical_address_of(state->framebuffer);
    }

    VI_ORIGIN = origin;
    VI_WIDTH = mode->width;
    VI_BURST = mode->burst;
    VI_LINES = mode->lines;
    VI_LINE_LENGTH = mode->line_length;
    VI_LEAP = mode->leap;
    VI_COLUMNS = columns;
    VI_ROWS = lines->rows;
    VI_BURST_ROWS = lines->burst_rows;
    VI_INTERRUPT_LINE = lines->interrupt_line;
    VI_X_SCALE = state->x_scale;
    VI_Y_SCALE = state->y_scale;
    VI_CONTROL = state->control;

    /* The records change places, and later changes start from what is shown. */
    next = shown;
    shown = state;
    *next = *shown;
}
