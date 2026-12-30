#ifndef LAMBO_GUEST_VIDEO_STATE_H
#define LAMBO_GUEST_VIDEO_STATE_H

#include "types.h"

/* Register values of one video mode; only the second word matters here. */
typedef struct {
    u32 type;
    u32 control;
} VideoMode;

/* What one frame shows. The library keeps two: the one on the screen and the
 * one that replaces it at the next retrace. */
typedef struct {
    u16 changes;                    /* CHANGE_... */
    u16 retraces;                   /* between two messages to the client */
    u32 framebuffer;
    const VideoMode *mode;
    u32 control;
    u32 queue;                      /* the client's, or 0 */
    u32 message;
} VideoState;
#define video_shown (*(VideoState **)0x8008d1a0u)
#define video_next (*(VideoState **)0x8008d1a4u)
enum { CHANGE_MODE = 0x01, CHANGE_FRAMEBUFFER = 0x10, CHANGE_BLACK = 0x20 };

#endif
