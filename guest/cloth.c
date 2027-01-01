#include "display_list.h"
#include "native_ticks.h"

/* Recovered USA waving cloth, draw_waving_cloth, runtime 0x80044FDC..0x80047AD8
 * (ROM 0x45BDC..0x486D8): the flag behind the menus and the cloth objects of
 * the race scene. Two round waves and a flat one move a grid of knots, which
 * then get normals for the lighting. Game thread.
 * Evidence and contracts: docs/race-helpers-source.md. */

typedef struct {
    f32 x, y, z;
    f32 unused_0c;
    f32 normal_x, normal_y, normal_z;   /* length 127 */
    f32 unused_1c;
} Knot;
_Static_assert(sizeof(Knot) == 0x20, "Knot stride");
#define knots ((Knot *)0x801777d0u)

typedef struct {
    s16 x, y, z, flag;
    s16 s, t;               /* 1/32 texel */
    u8 normal[3];           /* or a colour */
    u8 alpha;
} Vertex;
_Static_assert(sizeof(Vertex) == 0x10, "Vertex stride");
/* One buffer for each of the two frames in flight. */
#define cloth_vertices ((Vertex *)(0x8016f750u + (u32)((s32)task_index * 0x4040)))

/* Wave state, kept between frames. */
#define wave_time F32_AT(0x80089ae0u)       /* radians */
#define round_height F32_AT(0x80089ae4u)
#define small_height F32_AT(0x80089ae8u)
#define round_height_step F32_AT(0x80089aecu)
#define small_height_step F32_AT(0x80089af0u)
#define first_x_step F32_AT(0x80089af4u)
#define second_x_step F32_AT(0x80089af8u)
#define first_x F32_AT(0x80089afcu)         /* centres of the round waves */
#define first_y F32_AT(0x80089b00u)
#define second_x F32_AT(0x80089b04u)
#define second_y F32_AT(0x80089b08u)

#define TIME_STEP F64_AT(0x8008e328u)       /* 0.2 */
#define TIME_START F64_AT(0x8008e330u)      /* 25.1327412 */
#define TIME_CYCLE F64_AT(0x8008e338u)      /* 25.1327412 */
#define FIRST_RATE F64_AT(0x8008e340u)      /* 0.04166 */
#define SECOND_RATE 0.03125
#define FLAT_RATE F64_AT(0x8008e348u)       /* 0.020833 */
#define THIRD_X F64_AT(0x8008e350u)         /* 0.3333 */
#define THIRD_Y F64_AT(0x8008e358u)         /* 0.3333 */
#define THIRD_Z F64_AT(0x8008e360u)         /* 0.3333 */
#define HELD_EDGE 0.25                      /* how far the held edge still moves */
#define NORMAL_LENGTH 127.0f

typedef struct {
    s32 columns, rows;      /* of the grid: one spare line each way */
    s32 step_x, step_y;     /* between knots */
    s32 tile_width, tile_height;    /* texels in one square */
    s32 scenery;            /* nonzero for the race scene: no pole */
} Cloth;

static void move_waves(void) {
    wave_time = (f32)((f64)wave_time - TIME_STEP);
    if ((f64)wave_time < TIME_START) wave_time = (f32)((f64)wave_time + TIME_CYCLE);
    round_height += round_height_step;
    if (20.0f < round_height || round_height < 12.0f) round_height_step = -round_height_step;
    small_height += small_height_step;
    if (12.0f < small_height || small_height < 4.0f) small_height_step = -small_height_step;
    first_x += first_x_step;
    if (-160.0f < first_x || first_x < -360.0f) first_x_step = -first_x_step;
    second_x += second_x_step;
    /* The original turns the first centre back here, not the second. */
    if (-80.0f < second_x || second_x < -200.0f) first_x_step = -first_x_step;
}

static f32 wave(f32 distance, f64 rate) {
    return sine_of((f32)((f64)distance * rate + (f64)wave_time));
}

static void place_knots(const Cloth *cloth) {
    Knot *knot = knots;
    const s32 height = (cloth->rows - 1) * cloth->step_y, width = (cloth->columns - 1) * cloth->step_x;
    for (s32 y = 0; y < height; y += cloth->step_y) {
        for (s32 x = 0; x < width; x += cloth->step_x) {
            const f32 from_first_x = (f32)(x - 160) - first_x, from_first_y = (f32)(120 - y) - first_y;
            const f32 from_second_x = (f32)(x - 160) - second_x, from_second_y = (f32)(120 - y) - second_y;
            const f32 first = wave(square_root(from_first_x * from_first_x + from_first_y * from_first_y), FIRST_RATE);
            const f32 second =
                wave(square_root(from_second_x * from_second_x + from_second_y * from_second_y), SECOND_RATE);
            const f32 flat = wave(from_first_x, FLAT_RATE);
            knot->x = from_first_x + first_x;
            knot->y = from_first_y + flat * small_height + first_y;
            if (!cloth->scenery) knot->y -= (f32)(x >> 3);      /* the free end hangs */
            knot->z = first * round_height + second * small_height;
            ++knot;
        }
        ++knot;
    }
    const s32 end = (cloth->rows - 1) * cloth->columns;
    for (s32 i = 0; i < end; i += cloth->columns) knots[i].z = (f32)((f64)knots[i].z * HELD_EDGE);
}

/* The normal of the triangle from `corner` to `a` and `b`, with its x and y
 * made four times as strong. */
static void set_normal(Knot *knot, const Knot *corner, const Knot *a, const Knot *b) {
    const f32 ax = a->x - corner->x, ay = a->y - corner->y, az = a->z - corner->z;
    const f32 bx = b->x - corner->x, by = b->y - corner->y, bz = b->z - corner->z;
    const f32 x = (ay * bz - az * by) * 4.0f;
    const f32 y = (az * bx - ax * bz) * 4.0f;
    const f32 z = ax * by - ay * bx;
    const f32 scale = NORMAL_LENGTH / square_root(x * x + y * y + z * z);
    knot->normal_x = x * scale;
    knot->normal_y = y * scale;
    knot->normal_z = z * scale;
}

static void copy_normal(Knot *to, const Knot *from) {
    to->normal_x = from->normal_x;
    to->normal_y = from->normal_y;
    to->normal_z = from->normal_z;
}

static void light_knots(const Cloth *cloth) {
    const s32 columns = cloth->columns, rows = cloth->rows;
    Knot *knot = knots;
    for (s32 i = 0; i < rows - 2; ++i) {
        for (s32 j = 0; j < columns - 2; ++j, ++knot) set_normal(knot, knot, knot + columns, knot + 1);
        set_normal(knot, knot - 1, knot + columns, knot);
        knot += 2;
    }
    for (s32 j = 0; j < columns - 2; ++j, ++knot) set_normal(knot, knot, knot + 1, knot - columns);
    set_normal(knot, knot, knot - columns, knot - 1);

    /* The last row and column repeat their neighbours. */
    const s32 last_row = (rows - 1) * columns;
    for (s32 j = 0; j < columns; ++j) copy_normal(&knots[last_row + j], &knots[last_row - columns + j]);
    for (s32 i = 0; i < columns * rows; i += columns) copy_normal(&knots[i + columns - 1], &knots[i + columns - 2]);
    for (s32 i = 0; i < last_row; i += columns) {
        for (s32 j = 0; j < columns - 1; ++j) {
            Knot *const at = &knots[i + j];
            const Knot *const below = at + columns, *const right = at + 1;
            at->normal_x = (f32)((f64)(at->normal_x + below->normal_x + right->normal_x) * THIRD_X);
            at->normal_y = (f32)((f64)(at->normal_y + below->normal_y + right->normal_y) * THIRD_Y);
            at->normal_z = (f32)((f64)(at->normal_z + below->normal_z + right->normal_z) * THIRD_Z);
        }
    }
}

static void set_position(Vertex *vertex, const Knot *knot) {
    vertex->x = (s16)(s32)knot->x;
    vertex->y = (s16)(s32)knot->y;
    vertex->z = (s16)(s32)knot->z;
    vertex->flag = 0;
}

/* The conversion to unsigned bytes turns every negative normal into -1. */
static Vertex *add_vertex(Vertex *vertex, const Knot *knot, s32 s, s32 t) {
    set_position(vertex, knot);
    vertex->s = (s16)s;
    vertex->t = (s16)t;
    vertex->normal[0] = (u8)to_unsigned(knot->normal_x);
    vertex->normal[1] = (u8)to_unsigned(knot->normal_y);
    vertex->normal[2] = (u8)to_unsigned(knot->normal_z);
    vertex->alpha = (u8)to_unsigned(knot->normal_z * 2.0f);
    return vertex + 1;
}

static Vertex *set_black(Vertex *vertex) {
    vertex->s = vertex->t = 0;
    vertex->normal[0] = vertex->normal[1] = vertex->normal[2] = 0;
    vertex->alpha = 255;
    return vertex + 1;
}

/* A cord from the pole to a corner of the flag. */
static Vertex *add_cord(Vertex *vertex, const Knot *knot, s32 y) {
    set_position(vertex, knot);
    vertex = set_black(vertex);
    for (s32 i = 0; i < 2; ++i) {
        vertex->x = -170;
        vertex->y = (s16)(y + i * 5);
        vertex->z = vertex->flag = 0;
        vertex = set_black(vertex);
    }
    return vertex;
}

static void build_vertices(const Cloth *cloth) {
    const s32 columns = cloth->columns, s = cloth->tile_width * 32, t = cloth->tile_height * 32;
    const Knot *knot = knots;
    Vertex *vertex = cloth_vertices;
    for (s32 i = 0; i < cloth->rows - 2; ++i) {
        for (s32 j = 0; j < columns - 2; ++j, ++knot) {
            vertex = add_vertex(vertex, knot, 0, 0);
            vertex = add_vertex(vertex, knot + 1, s, 0);
            vertex = add_vertex(vertex, knot + columns + 1, s, t);
            vertex = add_vertex(vertex, knot + columns, 0, t);
        }
        knot += 2;
    }
    if (cloth->scenery) return;
    vertex = add_cord(vertex, knots, 115);
    add_cord(vertex, &knots[(cloth->rows - 2) * columns], 100 - (cloth->rows - 2) * cloth->step_y);
}

#define FIELD(value) ((u32)(value) & 0xfff)

/* Draws one square of the picture. */
static void draw_piece(const Cloth *cloth, u32 texture, s32 width, s32 x, const Vertex *vertex) {
    const u32 line = ((u32)((((cloth->tile_width + 2) >> 1) + 7) >> 3) & 0x1ff) << 9;
    const u32 last_t = FIELD((cloth->tile_height + 1) * 4);
    draw_command(SET_PICTURE | PIXELS_PALETTE_8 | FIELD((width >> 1) - 1), texture);
    draw_command(SET_TILE | PIXELS_PALETTE_8 | line, 0x07094250u);
    load_sync();
    draw_command(LOAD_TILE | FIELD(x * 2) << 12, 0x07000000u | FIELD((cloth->tile_width + x + 1) * 2) << 12 | last_t);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_PALETTE_4 | line, 0x00094250u);
    draw_command(SET_TILE_SIZE | FIELD(x * 4) << 12, FIELD((cloth->tile_width + x + 1) * 4) << 12 | last_t);
    draw_command(SET_TILE_SIZE, 0x00040040u);
    draw_command(LOAD_FOUR_VERTICES, (u32)vertex);
    draw_command(TWO_TRIANGLES | 0x060400, 0x00020004u);
}

__attribute__((section(".recomp_patch")))
void draw_waving_cloth(u32 texture, u32 palette, s32 knots_across, s32 knots_down, s32 step_x, s32 step_y,
                   s32 width_argument, s32 height, s32 tile_width, s32 tile_height, s32 scenery) {
    const Cloth cloth = {knots_across + 1, knots_down + 1, step_x, step_y,
                         (s16)tile_width, (s16)tile_height, (s16)scenery};
    const s32 width = (s16)width_argument;
    (void)height;
    if (cloth_waves != 0) {
        if (is_last_tick()) move_waves();
        place_knots(&cloth);
        light_knots(&cloth);
        build_vertices(&cloth);
        cloth_waves = 0;
    }
    pipe_sync();
    set_two_cycles();
    draw_command(SET_TEXTURE_FILTER, FILTER_SMOOTH);         /* smooth texture filter */
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_ON);     /* perspective */
    if (cloth.scenery) {
        clear_geometry(0x000c3000u);
        set_geometry(0x00030205u);
        set_render_mode(0xc8112078u);
    } else {
        clear_geometry(0x000d3001u);
        set_geometry(0x00020204u);
        set_render_mode(0x0c192048u);
    }
    draw_command(SET_COMBINE | 0x127fff, 0xfffff238u);
    draw_command(TEXTURE_ON, 0xffffffffu);
    set_palette_mode(0x8000u);
    load_palette(0, palette);

    const Vertex *vertex = cloth_vertices;
    const s32 bottom = (cloth.rows - 2) * cloth.tile_height, right = (cloth.columns - 2) * cloth.tile_width;
    for (s32 y = 0; y < bottom; y += cloth.tile_height) {
        for (s32 x = 0; x < right; x += cloth.tile_width, vertex += 4)
            draw_piece(&cloth, texture, width, x, vertex);
        texture += (u32)((width * cloth.tile_height) >> 1);
    }
    if (cloth.scenery) return;
    pipe_sync();
    set_combine(0xfffe793cu);
    clear_geometry(0x00020000u);                /* no lighting */
    draw_command(0x0400185fu, (u32)vertex);     /* the six vertices of the cords */
    draw_command(TWO_TRIANGLES | 0x000204, 0x00080a06u);
}
