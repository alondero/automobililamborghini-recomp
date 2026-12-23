#include "race_world.h"

/* Recovered USA storage of the skid marks. guest/skid_marks.c grows and draws
 * them.
 *   func_80015044  runtime 0x80014444  empties every trail
 *   func_80015E90  runtime 0x80015290  takes a piece for the current trail
 *   func_800161AC  runtime 0x800155AC  starts that piece at the wheel
 * Evidence and contracts: docs/track-geometry-source.md. */

typedef struct {
    f32 x, y, z;
} Point;
typedef struct {
    s16 newer, older;       /* -1 ends the trail; older also links free pieces */
    s16 triangle;           /* ground under the start */
    u8 unknown_06[2];
    f32 toward_x, toward_z; /* unit direction where the piece started */
    Point start[2], end[2]; /* left and right edge */
} Mark;
_Static_assert(sizeof(Mark) == 0x40, "Mark stride");
_Static_assert(__builtin_offsetof(Mark, start) == 0x10, "Mark start");

#define TRAILS 16                               /* four wheels for each player */
#define MARKS 16
#define NONE (-1)
#define marks(trail) ((Mark *)(0x800bb080u + (u32)((s32)(trail) * 0x400)))
#define newest_mark S16S(0x800bf080u)           /* by trail, as are the next three */
#define free_mark S16S(0x800bf0a0u)
#define wheel_point ((const Point *)0x800bf0e0u)
#define wheel_triangle S16S(0x800bf1a0u)

#define trail D_8009869C
#define mark S16_AT(0x800986a4u)
#define older_mark D_800986F8
#define newer_mark row
#define mark_index part_index
#define vertex_index D_800986A8
#define direction_x sine
#define direction_z cosine
#define HALF_WIDTH 16.0f

/* Vertices of the marks in view, for each of two frame buffers. */
typedef struct {
    s16 x, y, z;
    s16 unknown_06;
    s16 texture_s, texture_t;
    u8 color[3];
    u8 opacity;
} Vertex;
_Static_assert(sizeof(Vertex) == 0x10, "Vertex stride");
#define VERTICES 1024
#define frame_vertices(frame) ((Vertex *)(0x801675d0u + (frame) * 0x4000u))

static void make_black(Vertex *vertex) {
    vertex->texture_s = 512;
    vertex->texture_t = 1024;
    for (s32 i = 0; i < 3; ++i) vertex->color[i] = 0;
}

__attribute__((noinline, section(".recomp_patch")))
void func_80015044(void) {
    for (counter = 0; counter < TRAILS; ++counter) {
        for (mark_index = 0; mark_index < MARKS; ++mark_index) {
            marks(counter)[mark_index].newer = (s16)(mark_index - 1);
            marks(counter)[mark_index].older = (s16)(mark_index + 1);
        }
        marks(counter)[mark_index - 1].older = NONE;
        newest_mark[counter] = NONE;
        free_mark[counter] = 0;
    }
    for (vertex_index = 0; vertex_index < VERTICES; ++vertex_index) {
        make_black(&frame_vertices(0)[vertex_index]);
        make_black(&frame_vertices(1)[vertex_index]);
    }
}

/* Takes a free piece, or the oldest one, and makes it the newest. */
__attribute__((noinline, section(".recomp_patch")))
void func_80015E90(void) {
    Mark *const ring = marks(trail);
    mark = free_mark[trail];
    if (mark >= 0) {
        free_mark[trail] = ring[mark].older;
        newer_mark = newest_mark[trail];
        if (newer_mark >= 0) ring[newer_mark].newer = mark;
        newest_mark[trail] = mark;
        ring[mark].older = newer_mark;
        ring[mark].newer = NONE;
        return;
    }
    mark = newest_mark[trail];
    while (ring[mark].older != NONE) mark = ring[mark].older;
    older_mark = ring[mark].newer;
    ring[older_mark].older = NONE;
    ring[mark].newer = NONE;
    ring[mark].older = newest_mark[trail];
    older_mark = newest_mark[trail];
    newest_mark[trail] = mark;
    ring[older_mark].newer = mark;
}

/* The start is 32 units wide; the end begins one unit further on. */
__attribute__((noinline, section(".recomp_patch")))
void func_800161AC(void) {
    Mark *const piece = &marks(trail)[mark];
    piece->triangle = wheel_triangle[trail];
    piece->toward_x = direction_x;
    piece->toward_z = direction_z;
    near_x = wheel_point[trail].x;
    near_y = wheel_point[trail].y;
    near_z = wheel_point[trail].z;
    const f32 side_x = direction_z * HALF_WIDTH, side_z = direction_x * HALF_WIDTH;
    piece->start[0].x = near_x - side_x;
    piece->start[0].y = near_y;
    piece->start[0].z = side_z + near_z;
    piece->start[1].x = side_x + near_x;
    piece->start[1].y = near_y;
    piece->start[1].z = near_z - side_z;
    piece->end[0].x = side_x + near_x + direction_x;
    piece->end[0].y = near_y;
    piece->end[0].z = near_z - side_z + direction_z;
    piece->end[1].x = near_x - side_x + direction_x;
    piece->end[1].y = near_y;
    piece->end[1].z = side_z + near_z + direction_z;
}
