#ifndef LAMBO_GUEST_TRACK_EFFECTS_H
#define LAMBO_GUEST_TRACK_EFFECTS_H

#include "race_world.h"

/* Smoke, spray and tire marks. Evidence: docs/track-geometry-source.md. */

/* One puff. A small script in ROM data changes its image and size. */
#define PUFFS 30
typedef struct {
    s16 script;
    s16 newer, older;       /* -1 ends the list; older also links free puffs */
    s16 position;           /* in the script, in words */
    s16 wait;               /* ticks between two script steps */
    s16 ticks;              /* left of the wait; -1 before the first step */
    u32 program;
    u8 unknown_10[2];
    s16 image;
    s32 unknown_14;
    u32 palette;
    s32 x, y, z;
    s32 drift[3];           /* units times 65536, for each tick */
    f32 scale[3];
} Puff;
_Static_assert(sizeof(Puff) == 0x40, "Puff stride");
_Static_assert(__builtin_offsetof(Puff, image) == 0x12, "Puff image");
_Static_assert(__builtin_offsetof(Puff, palette) == 0x18, "Puff palette");
_Static_assert(__builtin_offsetof(Puff, drift) == 0x28, "Puff drift");
_Static_assert(__builtin_offsetof(Puff, scale) == 0x34, "Puff scale");
#define puffs(list) ((Puff *)(0x800a4860u + (u32)((s32)(list) * (PUFFS * 0x40))))

/* Where each player wheel touches the ground, by player and wheel. */
typedef struct {
    f32 x, y, z;
} SkidPoint;
#define tire_points ((SkidPoint *)0x800bf0e0u)

/* One piece of a tire mark, in a ring for each player wheel. */
#define TRAILS 16
#define MARKS 16
typedef struct {
    s16 newer, older;       /* -1 ends the trail; older also links free pieces */
    s16 ground;             /* triangle under the start */
    u8 unknown_06[2];
    f32 toward_x, toward_z; /* unit direction where the piece started */
    SkidPoint start[2], end[2];     /* left and right edge */
} Mark;
_Static_assert(sizeof(Mark) == 0x40, "Mark stride");
_Static_assert(__builtin_offsetof(Mark, start) == 0x10, "Mark start");
_Static_assert(__builtin_offsetof(Mark, end) == 0x28, "Mark end");
#define marks(trail) ((Mark *)(0x800bb080u + (u32)((s32)(trail) * (MARKS * 0x40))))

/* Vertices of the marks in view, for each of two frame buffers. */
#define SKID_VERTICES 1024
typedef struct {
    s16 x, y, z;
    s16 unknown_06;
    s16 texture_s, texture_t;
    u8 color[3];
    u8 opacity;
} SkidVertex;
_Static_assert(sizeof(SkidVertex) == 0x10, "SkidVertex stride");
#define skid_vertices(frame) ((SkidVertex *)(0x801675d0u + (u32)((s32)(frame) * (SKID_VERTICES * 0x10))))

#endif
