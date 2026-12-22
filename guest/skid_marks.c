#include "display_list.h"

/* Recovered USA skid marks. Game thread.
 *   func_800152BC  runtime 0x800146BC  grows the marks, once an update
 *   func_800165FC  runtime 0x800159FC  draws them, once a view
 * Every wheel of the four players has a ring of flat pieces on the ground. The
 * vehicle step asks for a mark; the first pass stretches the newest piece to the
 * wheel and starts another where the mark becomes long or bends.
 * Evidence and contracts: docs/race-helpers-source.md. */

typedef struct {
    f32 x, y, z;
} Point;
typedef struct {
    s16 newer, older;       /* -1 ends the trail */
    u8 unknown_04[4];
    f32 toward_x, toward_z; /* unit direction where the piece started */
    Point start[2], end[2]; /* left and right edge */
} Mark;
_Static_assert(sizeof(Mark) == 0x40, "Mark stride");
_Static_assert(__builtin_offsetof(Mark, end) == 0x28, "Mark end");

#define TRAILS 16                               /* four wheels for each player */
#define marks(trail) ((Mark *)(0x800bb080u + (u32)((s32)(trail) * 0x400)))
#define newest_mark S16S(0x800bf080u)           /* by trail, as are the next three */
#define trail_state S16S(0x800bf0c0u)
#define wheel_point ((const Point *)0x800bf0e0u)
#define wheel_triangle S16S(0x800bf1a0u)
enum { TRAIL_IDLE, TRAIL_START, TRAIL_DRAW, TRAIL_FINISH, TRAIL_STATE_MASK = 3 };
#define triangle U32_AT(0x800ce684u)

#define trail D_8009869C
#define car S16_AT(0x800986a0u)
#define mark S16_AT(0x800986a4u)
#define direction_x sine
#define direction_z cosine
#define middle_x wall_x
#define middle_z wall_z

#define HALF_WIDTH 16.0f
#define OVERLAP 2.0f
/* Vertices of the marks in view, for one of two frame buffers. */
typedef struct {
    s16 x, y, z;
    u8 unknown_06[10];
} Vertex;
_Static_assert(sizeof(Vertex) == 0x10, "Vertex stride");
#define frame_buffer S16_AT(0x8008c184u)
#define vertex_count S16_AT(0x800bb078u)
#define next_vertex ((Vertex *)(0x801675d0u + (u32)((s32)frame_buffer * 0x4000 + (s32)vertex_count * 0x10)))
#define VERTICES 1024
#define WORLD_SCALE_MATRIX 0x800a2cc0u
#define EMITTER 0x800159fcu
#define NEWEST_OPACITY 160
#define FARTHEST 8000.0f
#define SCALE_X F64_AT(0x8008d930u)             /* 0.01 */
#define SCALE_Z F64_AT(0x8008d938u)             /* 0.01 */

#define LONGEST 300.0f
#define SHORTEST 75.0f                          /* a shorter piece may bend */
#define BEND F64_AT(0x8008d928u)                /* 0.866, the cosine of 30 degrees */

void func_80015E90(void);                       /* takes the next piece of the ring */
void func_800161AC(void);                       /* starts it at the wheel */

/* Halfway between where the car moves and where it faces, or where it faces
 * backwards; the facing alone at a crawl. */
static void find_direction(void) {
    direction_x = vehicles[car].velocity_x;
    direction_z = vehicles[car].velocity_z;
    work = func_80075720(direction_x * direction_x + direction_z * direction_z);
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
    work = 1.0f / func_80075720(direction_x * direction_x + direction_z * direction_z);
    direction_x = direction_x * work;
    direction_z = direction_z * work;
}

/* Moves the end of the newest piece to the wheel. */
static void stretch_mark(void) {
    mark = newest_mark[trail];
    near_x = wheel_point[trail].x;
    near_y = wheel_point[trail].y;
    near_z = wheel_point[trail].z;
    Mark *const piece = &marks(trail)[mark];
    piece->end[0].x = direction_z * HALF_WIDTH + near_x + direction_x * OVERLAP;
    piece->end[0].y = near_y;
    piece->end[0].z = near_z - direction_x * HALF_WIDTH + direction_z * OVERLAP;
    piece->end[1].x = near_x - direction_z * HALF_WIDTH + direction_x * OVERLAP;
    piece->end[1].y = near_y;
    piece->end[1].z = direction_x * HALF_WIDTH + near_z + direction_z * OVERLAP;
}

static void next_mark(void) {
    func_80015E90();
    func_800161AC();
}

static void draw_trail(void) {
    stretch_mark();
    triangle = (u32)&sectors[wheel_triangle[trail]];
    if (((const Sector *)triangle)->field_0e != 0) {
        trail_state[trail] = TRAIL_IDLE;
        return;
    }
    const Mark *const piece = &marks(trail)[mark];
    middle_x = (f32)((f64)(piece->start[1].x + piece->start[0].x) * 0.5);
    middle_z = (f32)((f64)(piece->start[1].z + piece->start[0].z) * 0.5);
    delta_x = near_x - middle_x;
    delta_z = near_z - middle_z;
    work = func_80075720(delta_x * delta_x + delta_z * delta_z);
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
void func_800152BC(void) {
    for (trail = 0; trail < TRAILS; ++trail) {
        car = vehicle_of_channel[(trail >> 2) + 1];
        find_direction();
        switch (trail_state[trail] & TRAIL_STATE_MASK) {
        case TRAIL_START:
            next_mark();
            ++trail_state[trail];
            break;
        case TRAIL_DRAW:
            draw_trail();
            break;
        case TRAIL_FINISH:
            stretch_mark();
            trail_state[trail] = TRAIL_IDLE;
            break;
        }
    }
}

static void add_vertex(f32 x, f32 y, f32 z) {
    Vertex *const vertex = next_vertex;
    vertex->x = (s16)(s32)x;
    vertex->y = (s16)(s32)y;
    vertex->z = (s16)(s32)z;
    ++vertex_count;
}

/* The vertices are relative to the piece's first corner. */
static void draw_piece(const Mark *piece, u8 opacity) {
    func_80075278(matrix_at(matrix_index), (f32)((f64)near_x * SCALE_X), 0.0f, (f32)((f64)near_z * SCALE_Z));
    draw_command(PUSH_LOAD_MATRIX, matrix_physical(matrix_index));
    ++matrix_index;
    draw_command(MULTIPLY_MATRIX, rsp_address(WORLD_SCALE_MATRIX));
    pipe_sync();
    draw_command(0xfa000100u, 0x01010100u | opacity);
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
        work = func_80075720(delta_x * delta_x + delta_z * delta_z);
        cosine = (camera_forward_z[now_channel] * delta_z + delta_x * camera_forward_x[now_channel]) / work;
        if (work < FARTHEST && 0.5 < (f64)cosine) draw_piece(piece, opacity);
        opacity = (u8)(opacity - 8);
        mark = piece->older;
        if (vertex_count >= VERTICES) return 0;
    } while (mark != -1);
    return 1;
}

__attribute__((section(".recomp_patch")))
void func_800165FC(void) {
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
    draw_command(0xbb000000u, 0xffffffffu);
    for (trail = 0; trail < TRAILS; ++trail)
        if (!draw_marks(eye_x, eye_z)) break;
    lambo_emitter_end(EMITTER);
}
