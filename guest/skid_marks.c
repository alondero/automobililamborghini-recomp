#include "display_list.h"
#include "host_settings.h"
#include "track_effects.h"

/* Recovered USA skid marks. Game thread.
 *   update_skid_marks  runtime 0x800146BC  grows the marks, once an update
 *   draw_skid_marks  runtime 0x800159FC  draws them, once a view
 * Every wheel of the four players has a ring of flat pieces on the ground. The
 * vehicle step asks for a mark; the first pass stretches the newest piece to the
 * wheel and starts another where the mark becomes long or bends.
 * Evidence and contracts: docs/race-helpers-source.md. */

enum { TRAIL_IDLE, TRAIL_START, TRAIL_DRAW, TRAIL_FINISH, TRAIL_STATE_MASK = 3 };
#define triangle triangle_address

#define trail scratch_vehicle
#define car part_index
#define mark index_a
#define direction_x sine
#define direction_z cosine
#define middle_x wall_x
#define middle_z wall_z

#define HALF_WIDTH 16.0f
#define OVERLAP 2.0f
#define next_vertex (&skid_vertices(task_index)[skid_vertex_count])
#define EMITTER 0x800159fcu
#define NEWEST_OPACITY 160
#define FARTHEST 8000.0f
#define SCALE_X F64_AT(0x8008d930u)             /* 0.01 */
#define SCALE_Z F64_AT(0x8008d938u)             /* 0.01 */

#define LONGEST 300.0f
#define SHORTEST 75.0f                          /* a shorter piece may bend */
#define BEND F64_AT(0x8008d928u)                /* 0.866, the cosine of 30 degrees */

void take_skid_piece(void);                       /* takes the next piece of the ring */
void start_skid_piece(void);                       /* starts it at the wheel */

/* Halfway between where the car moves and where it faces, or where it faces
 * backwards; the facing alone at a crawl. */
static void find_direction(void) {
    direction_x = vehicles[car].velocity_x;
    direction_z = vehicles[car].velocity_z;
    work = square_root(direction_x * direction_x + direction_z * direction_z);
    if (!(1.0f <= work)) {
        direction_x = vehicles[car].facing_x;
        direction_z = vehicles[car].facing_z;
        return;
    }
    work = 1.0f / work;
    delta_x = vehicles[car].facing_x;
    delta_z = vehicles[car].facing_z;
    if (0.0f <= direction_x * delta_x + direction_z * delta_z) {
        direction_x = direction_x * work + delta_x;
        direction_z = direction_z * work + delta_z;
    } else {
        direction_x = delta_x - direction_x * work;
        direction_z = delta_z - direction_z * work;
    }
    work = 1.0f / square_root(direction_x * direction_x + direction_z * direction_z);
    direction_x = direction_x * work;
    direction_z = direction_z * work;
}

/* Moves the end of the newest piece to the wheel. */
static void stretch_mark(void) {
    mark = newest_mark[trail];
    near_x = tire_points[trail].x;
    near_y = tire_points[trail].y;
    near_z = tire_points[trail].z;
    Mark *const piece = &marks(trail)[mark];
    piece->end[0].x = direction_z * HALF_WIDTH + near_x + direction_x * OVERLAP;
    piece->end[0].y = near_y;
    piece->end[0].z = near_z - direction_x * HALF_WIDTH + direction_z * OVERLAP;
    piece->end[1].x = near_x - direction_z * HALF_WIDTH + direction_x * OVERLAP;
    piece->end[1].y = near_y;
    piece->end[1].z = direction_x * HALF_WIDTH + near_z + direction_z * OVERLAP;
}

static void next_mark(void) {
    take_skid_piece();
    start_skid_piece();
}

static void draw_trail(void) {
    stretch_mark();
    triangle = (u32)&sectors[wheel_triangle[trail]];
    if (((const Sector *)triangle)->surface != 0) {
        tire_trails[trail] = TRAIL_IDLE;
        return;
    }
    const Mark *const piece = &marks(trail)[mark];
    middle_x = (f32)((f64)(piece->start[1].x + piece->start[0].x) * 0.5);
    middle_z = (f32)((f64)(piece->start[1].z + piece->start[0].z) * 0.5);
    delta_x = near_x - middle_x;
    delta_z = near_z - middle_z;
    work = square_root(delta_x * delta_x + delta_z * delta_z);
    if (LONGEST < work) {
        next_mark();
        return;
    }
    if (!(SHORTEST < work)) return;
    work = 1.0f / work;
    delta_x = delta_x * work;
    delta_z = delta_z * work;
    angle = piece->toward_z * delta_z + piece->toward_x * delta_x;
    if ((f64)angle < BEND) next_mark();
}

__attribute__((section(".recomp_patch")))
void update_skid_marks(void) {
    for (trail = 0; trail < TRAILS; ++trail) {
        car = vehicle_of_channel[(trail >> 2) + 1];
        find_direction();
        switch (tire_trails[trail] & TRAIL_STATE_MASK) {
        case TRAIL_START:
            next_mark();
            ++tire_trails[trail];
            break;
        case TRAIL_DRAW:
            draw_trail();
            break;
        case TRAIL_FINISH:
            stretch_mark();
            tire_trails[trail] = TRAIL_IDLE;
            break;
        }
    }
}

static void add_vertex(f32 x, f32 y, f32 z) {
    SkidVertex *const vertex = next_vertex;
    vertex->x = (s16)(s32)x;
    vertex->y = (s16)(s32)y;
    vertex->z = (s16)(s32)z;
    ++skid_vertex_count;
}

/* The vertices are relative to the piece's first corner. */
static void draw_piece(const Mark *piece, u8 opacity) {
    make_move_matrix(matrix_at(matrix_index), (f32)((f64)near_x * SCALE_X), 0.0f, (f32)((f64)near_z * SCALE_Z));
    draw_command(PUSH_LOAD_MATRIX, matrix_physical(matrix_index));
    ++matrix_index;
    draw_command(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
    pipe_sync();
    draw_command(SET_PRIMITIVE_COLOR | 0x100, 0x01010100u | opacity);
    draw_command(LOAD_FOUR_VERTICES, (u32)next_vertex);
    draw_square();
    add_vertex(0.0f, piece->start[0].y, 0.0f);
    add_vertex(piece->start[1].x - near_x, piece->start[1].y, piece->start[1].z - near_z);
    add_vertex(piece->end[0].x - near_x, piece->end[0].y, piece->end[0].z - near_z);
    add_vertex(piece->end[1].x - near_x, piece->end[1].y, piece->end[1].z - near_z);
}

/* Older pieces are fainter. Returns 0 when the vertices run out. */
static s32 draw_marks(f32 eye_x, f32 eye_z) {
    u8 opacity = NEWEST_OPACITY;
    mark = newest_mark[trail];
    if (mark < 0) return 1;
    do {
        const Mark *const piece = &marks(trail)[mark];
        near_x = piece->start[0].x;
        near_z = piece->start[0].z;
        delta_x = near_x - eye_x;
        delta_z = near_z - eye_z;
        work = square_root(delta_x * delta_x + delta_z * delta_z);
        cosine = (camera_forward_z[now_channel] * delta_z + delta_x * camera_forward_x[now_channel]) / work;
        if (work < FARTHEST && 0.5 < (f64)cosine) draw_piece(piece, opacity);
        opacity = (u8)(opacity - 8);
        mark = piece->older;
        if (skid_vertex_count >= SKID_VERTICES) return 0;
    } while (mark != -1);
    return 1;
}

__attribute__((section(".recomp_patch")))
void draw_skid_marks(void) {
    if (!lambo_original_effects()) return;
    lambo_emitter_begin(EMITTER);
    /* The cone of view starts behind the camera's subject. */
    const f32 back = (f32)(camera_distance[viewport] + 1000);
    const f32 eye_x = camera_x[now_channel] - back * camera_forward_x[now_channel];
    const f32 eye_z = camera_z[now_channel] - back * camera_forward_z[now_channel];
    pipe_sync();
    set_two_cycles();
    set_render_mode(0xc8104a50u);
    set_combine(0xfffe7638u);
    clear_geometry(0x000e3000u);
    set_geometry(0x00010205u);
    draw_command(TEXTURE_OFF, 0xffffffffu);
    for (trail = 0; trail < TRAILS; ++trail)
        if (!draw_marks(eye_x, eye_z)) break;
    lambo_emitter_end(EMITTER);
}
