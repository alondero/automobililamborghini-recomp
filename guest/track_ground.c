#include "race_world.h"

/* Recovered USA queries of the collision surface. Game thread. A position is
 * followed from triangle to triangle across the edge it lies outside.
 *   ground_brightness  runtime 0x800102D4  brightness of the ground under a car
 *   track_sector  runtime 0x80013500  triangle under a point
 *   find_ground_height  runtime 0x80013790  ground height under local_x, local_z
 *   find_wall  runtime 0x80059BB0  first wall towards local_x, local_z
 * Evidence and contracts: docs/race-helpers-source.md. */

#define triangle ((const Sector *)triangle_address)
#define now_sector index_a
#define now_row third_index
#define vertex_a corner_a
#define vertex_b corner_b
#define vertex_c corner_c
#define query_x F32_AT(0x80098ec4u)
#define query_z F32_AT(0x80098eccu)
#define plane_x frame_x
#define plane_y frame_y
#define plane_z frame_z
#define normal_x tangent_x
#define normal_y tangent_y
#define normal_z tangent_z
#define corner_distance normal_y
#define second_y F32_AT(0x800a2bccu)
#define third_y F32_AT(0x800a2bd8u)

#define COLOR_SCALE 0.001953125     /* 1 / 512 */
#define RIDE_HEIGHT 5.0f
#define INSIDE -1

static void use_track_segments(void) {
    track_segments = (TrackSegment *)vehicles[track_object].model;
}

/* A row's x (axis 0) or z (axis 1) origin. The host adds what an imported
 * track's origin needs beyond 16 bits; it is zero on the authored tracks. */
static f32 row_origin(s32 axis) {
    const TrackSegment *const segment = &track_segments[now_row];
    return (f32)((axis ? segment->origin_z : segment->origin_x) +
                 lambo_scene_row_residual((u32)segment, (u32)axis));
}

static void enter_triangle(f32 x, f32 z) {
    triangle_address = (u32)&sectors[now_sector];
    now_row = triangle->segment;
    local_x = x - row_origin(0);
    local_z = z - row_origin(1);
}

/* The original passes the second edge's vertices in reverse. */
static s32 crossed_edge(void) {
    if (inside_triangle_edge(triangle->vertex[0], triangle->vertex[1], triangle->vertex[2])) return 0;
    if (inside_triangle_edge(triangle->vertex[2], triangle->vertex[1], triangle->vertex[0])) return 1;
    if (inside_triangle_edge(triangle->vertex[2], triangle->vertex[0], triangle->vertex[1])) return 2;
    return INSIDE;
}

/* This copy passes them in order. */
static s32 crossed_wall_edge(void) {
    if (inside_triangle_edge(triangle->vertex[0], triangle->vertex[1], triangle->vertex[2])) return 0;
    if (inside_triangle_edge(triangle->vertex[1], triangle->vertex[2], triangle->vertex[0])) return 1;
    if (inside_triangle_edge(triangle->vertex[2], triangle->vertex[0], triangle->vertex[1])) return 2;
    return INSIDE;
}

__attribute__((section(".recomp_patch")))
s32 track_sector(s32 vehicle, s32 sector, f32 x, f32 z) {
    (void)vehicle;
    now_sector = (s16)sector;
    s16 previous = (s16)sector;
    use_track_segments();
    for (;;) {
        enter_triangle(x, z);
        const s32 edge = crossed_edge();
        if (edge == INSIDE || triangle->neighbor[edge] == previous) return now_sector;
        previous = now_sector;
        now_sector = triangle->neighbor[edge];
        if (now_sector < 0) return previous;
    }
}

static f32 vertex_shade(s16 index) {
    const u8 *color = track_vertices[index].color;
    const f32 shade = (f32)((f64)(f32)(color[0] + color[1] + color[2]) * COLOR_SCALE);
    return 1.0 < (f64)shade ? 1.0f : shade;
}

/* Blends the vertex brightness along the line from the first vertex through
 * the car to the opposite edge. */
__attribute__((section(".recomp_patch")))
f32 ground_brightness(s32 channel_argument) {
    const s16 channel = (s16)channel_argument;
    use_track_segments();
    now_sector = racers[channel].sector;
    vertex_a = (s16)sectors[now_sector].vertex[0];
    vertex_b = (s16)sectors[now_sector].vertex[1];
    vertex_c = (s16)sectors[now_sector].vertex[2];
    f32 shade_a = vertex_shade(vertex_a);
    f32 shade_b = vertex_shade(vertex_b);
    const f32 shade_c = vertex_shade(vertex_c);

    along_x = (f32)track_vertices[vertex_a].x;
    along_z = (f32)track_vertices[vertex_a].z;
    point_b_x = (f32)track_vertices[vertex_b].x;
    point_b_z = (f32)track_vertices[vertex_b].z;
    point_c_x = (f32)track_vertices[vertex_c].x;
    point_c_z = (f32)track_vertices[vertex_c].z;
    scratch_vehicle = vehicle_of_channel[channel];
    now_row = sectors[now_sector].segment;
    local_x = vehicles[scratch_vehicle].position_x - row_origin(0) - along_x;
    local_z = vehicles[scratch_vehicle].position_z - row_origin(1) - along_z;

    tangent_x = point_c_x - point_b_x;
    tangent_z = point_c_z - point_b_z;
    work = 1.0f / square_root(tangent_x * tangent_x + tangent_z * tangent_z);
    delta_x = point_b_x - along_x;
    delta_z = point_b_z - along_z;
    reach = (delta_z * tangent_x - delta_x * tangent_z) * work;
    work_b = (local_z * tangent_x - local_x * tangent_z) * work;
    f32 outward = work_b / reach;
    if (1.0 < (f64)outward) outward = 1.0f;

    near_x = local_x / outward + along_x;
    near_z = local_z / outward + along_z;
    tangent_x = near_x - point_b_x;
    tangent_z = near_z - point_b_z;
    corner_distance = square_root(tangent_x * tangent_x + tangent_z * tangent_z);
    f32 across = corner_distance * work;
    if (1.0 < (f64)across) across = 1.0f;
    shade_b = shade_b - (shade_b - shade_c) * across;
    shade_a = shade_a - (shade_a - shade_b) * outward;
    return 1.0 < (f64)shade_a ? 1.0f : shade_a;
}

/* Leaves the triangle in 0x800CE684 and its number in 0x800986A4; the callers
 * read the surface from them. */
__attribute__((section(".recomp_patch")))
void find_ground_height(void) {
    query_x = local_x;
    query_z = local_z;
    s16 previous = racers[now_channel].sector;
    now_sector = previous;
    use_track_segments();
    for (;;) {
        enter_triangle(query_x, query_z);
        const s32 edge = crossed_edge();
        if (edge == INSIDE || triangle->neighbor[edge] == previous) break;
        previous = now_sector;
        now_sector = triangle->neighbor[edge];
        if (now_sector == -1) {
            now_sector = previous;
            break;
        }
    }

    triangle_address = (u32)&sectors[now_sector];
    vertex_a = (s16)triangle->vertex[0];
    vertex_b = (s16)triangle->vertex[1];
    vertex_c = (s16)triangle->vertex[2];
    plane_x = (f32)track_vertices[vertex_a].x;
    plane_y = (f32)track_vertices[vertex_a].y;
    plane_z = (f32)track_vertices[vertex_a].z;
    normal_x = (f32)track_vertices[vertex_b].x;
    normal_y = (f32)track_vertices[vertex_b].y;
    normal_z = (f32)track_vertices[vertex_b].z;
    point_b_x = plane_x - normal_x;
    second_y = plane_y - normal_y;
    point_b_z = plane_z - normal_z;
    point_c_x = (f32)track_vertices[vertex_c].x - normal_x;
    third_y = (f32)track_vertices[vertex_c].y - normal_y;
    point_c_z = (f32)track_vertices[vertex_c].z - normal_z;
    normal_x = point_b_z * third_y - second_y * point_c_z;
    normal_y = point_b_x * point_c_z - point_b_z * point_c_x;
    normal_z = second_y * point_c_x - point_b_x * third_y;
    now_row = triangle->segment;
    plane_x += row_origin(0);
    plane_z += row_origin(1);
    delta_x = plane_x * normal_x + plane_y * normal_y + plane_z * normal_z;
    delta_y = query_x * normal_x + query_z * normal_z;
    local_y = vehicles[track_object].position_y + (delta_x - delta_y) / normal_y + RIDE_HEIGHT;
}

/* Returns 1 with a point on the wall in wall_x, wall_z and the wall's unit
 * direction in along_x, along_z, or 0 when the walk ends on the track. */
__attribute__((section(".recomp_patch")))
s32 find_wall(s32 sector) {
    use_track_segments();
    now_sector = (s16)sector;
    s16 previous = (s16)sector;
    query_x = local_x;
    query_z = local_z;
    s32 edge;
    do {
        enter_triangle(query_x, query_z);
        edge = crossed_wall_edge();
        if (edge == INSIDE || triangle->neighbor[edge] == previous) return 0;
        previous = now_sector;
        now_sector = triangle->neighbor[edge];
    } while (now_sector >= 0);

    vertex_a = (s16)triangle->vertex[edge];
    vertex_b = (s16)triangle->vertex[edge == 2 ? 0 : edge + 1];
    wall_x = (f32)track_vertices[vertex_a].x;
    wall_z = (f32)track_vertices[vertex_a].z;
    along_x = (f32)track_vertices[vertex_b].x - wall_x;
    along_z = (f32)track_vertices[vertex_b].z - wall_z;
    work = 1.0f / square_root(along_x * along_x + along_z * along_z);
    along_x *= work;
    along_z *= work;
    wall_x += row_origin(0);
    wall_z += row_origin(1);
    return 1;
}
