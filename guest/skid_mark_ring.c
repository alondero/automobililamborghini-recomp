#include "track_effects.h"

/* Recovered USA storage of the skid marks. guest/skid_marks.c grows and draws
 * them.
 *   empty_skid_trails  runtime 0x80014444  empties every trail
 *   take_skid_piece  runtime 0x80015290  takes a piece for the current trail
 *   start_skid_piece  runtime 0x800155AC  starts that piece at the wheel
 * Evidence and contracts: docs/track-geometry-source.md. */

#define NONE (-1)
#define free_mark S16S(0x800bf0a0u)

#define trail scratch_vehicle
#define mark index_a
#define older_mark second_index
#define newer_mark row
#define mark_index part_index
#define vertex_index block_index
#define direction_x sine
#define direction_z cosine
#define HALF_WIDTH 16.0f

static void make_black(SkidVertex *vertex) {
    vertex->texture_s = 512;
    vertex->texture_t = 1024;
    for (s32 i = 0; i < 3; ++i) vertex->color[i] = 0;
}

__attribute__((noinline, section(".recomp_patch")))
void empty_skid_trails(void) {
    for (counter = 0; counter < TRAILS; ++counter) {
        for (mark_index = 0; mark_index < MARKS; ++mark_index) {
            marks(counter)[mark_index].newer = (s16)(mark_index - 1);
            marks(counter)[mark_index].older = (s16)(mark_index + 1);
        }
        marks(counter)[mark_index - 1].older = NONE;
        newest_mark[counter] = NONE;
        free_mark[counter] = 0;
    }
    for (vertex_index = 0; vertex_index < SKID_VERTICES; ++vertex_index) {
        make_black(&skid_vertices(0)[vertex_index]);
        make_black(&skid_vertices(1)[vertex_index]);
    }
}

/* Takes a free piece, or the oldest one, and makes it the newest. */
__attribute__((noinline, section(".recomp_patch")))
void take_skid_piece(void) {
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
void start_skid_piece(void) {
    Mark *const piece = &marks(trail)[mark];
    piece->ground = wheel_triangle[trail];
    piece->toward_x = direction_x;
    piece->toward_z = direction_z;
    near_x = tire_points[trail].x;
    near_y = tire_points[trail].y;
    near_z = tire_points[trail].z;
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
