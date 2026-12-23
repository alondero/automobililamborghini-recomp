#include "race_world.h"

/* Recovered USA geometry on the ground plane.
 *   func_80014AC0  runtime 0x80013EC0  is a point outside a triangle's edge?
 *   func_80037F5C  runtime 0x8003735C  direction of a vector in degrees
 * Evidence and contracts: docs/track-geometry-source.md. */

/* The other two sides of the test, from the edge's first corner. */
#define inner_x F32_AT(0x800a2bc8u)
#define inner_z F32_AT(0x800a2bd0u)
#define point_x F32_AT(0x800a2bd4u)
#define point_z F32_AT(0x800a2bdcu)

/* One halving of the angle: rotate by it when the vector is steeper. */
typedef struct {
    f32 turn_cosine, turn_sine, degrees;
    u8 unknown_0c[4];
} Turn;
_Static_assert(sizeof(Turn) == 0x10, "Turn stride");
#define turns ((const Turn *)0x800899f0u)       /* 45 degrees, then each time half */
#define TURNS 10

/* Edge a-b, with c the corner across from it. The point is local_x, local_z.
 * A point on the edge counts as inside when c is to the left of it or on its
 * line, and as outside when c is to the right. */
__attribute__((noinline, section(".recomp_patch")))
s32 func_80014AC0(s32 a, s32 b, s32 c) {
    const TrackVertex *const vertices = track_vertices;
    const TrackVertex *const first = &vertices[(s16)a];
    const TrackVertex *const second = &vertices[(s16)b];
    const TrackVertex *const third = &vertices[(s16)c];
    wall_x = first->x;
    wall_z = first->z;
    along_x = (f32)second->x - wall_x;
    along_z = (f32)second->z - wall_z;
    inner_x = (f32)third->x - wall_x;
    inner_z = (f32)third->z - wall_z;
    point_x = local_x - wall_x;
    point_z = local_z - wall_z;
    const f32 side = point_z * along_x - point_x * along_z;
    if (0.0f <= inner_z * along_x - inner_x * along_z) return !(0.0f <= side);
    return !(side < 0.0f);
}

/* Turns the vector into the first quadrant, then towards the first axis by
 * smaller and smaller steps, and adds up the turns. */
__attribute__((noinline, section(".recomp_patch")))
f32 func_80037F5C(f32 along, f32 across) {
    f32 degrees = 0.0f;
    if (across < 0.0f) {
        if (along < 0.0f) {
            degrees = 180.0f;
            along = -along;
            across = -across;
        } else {
            const f32 old_along = along;
            degrees = 270.0f;
            along = -across;
            across = old_along;
        }
    } else if (along < 0.0f) {
        const f32 old_along = along;
        degrees = 90.0f;
        along = across;
        across = -old_along;
    }
    for (s32 i = 0; i < TURNS; ++i) {
        const Turn *const turn = &turns[i];
        if (!(along < turn->turn_cosine)) continue;
        degrees += turn->degrees;
        sine = turn->turn_sine;
        cosine = turn->turn_cosine;
        angle = along;
        along = along * cosine + across * sine;
        across = across * cosine - angle * sine;
    }
    return degrees;
}
