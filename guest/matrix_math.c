#include "race_world.h"

/* Recovered USA matrix builders, runtime 0x80072E34, 0x80074590..0x80075C68
 * and 0x8007EC30..0x8007EE9C. Each kind of matrix has a float version and one
 * that writes the fixed-point form the graphics microcode reads. Evidence:
 * docs/math-library-source.md. */

#define MATRIX __attribute__((noinline, section(".recomp_patch")))

void make_unit_vector(f32 *x, f32 *y, f32 *z);         /* unit vector */

typedef f32 Matrix[4][4];
/* 16.16 elements: all integer halves first, then all fractions, two to a word. */
typedef struct { u32 whole[4][2], fraction[4][2]; } FixedMatrix;
_Static_assert(sizeof(FixedMatrix) == 0x40, "FixedMatrix size");
/* Two directional lights that carry the view's right and up directions. */
typedef struct {
    u8 color[3], pad_3, color_copy[3], pad_7;
    s8 direction[3];
    u8 pad_b[5];
} Light;
_Static_assert(sizeof(Light) == 0x10, "Light stride");
/* A turn about an axis that need not have length 1. */
typedef struct { f32 degrees, x, y, z; } Turn;
typedef struct { f32 x, y, z; } Vector;

#define RADIANS_PER_DEGREE F64_AT(0x8008eca0u)
#define RADIANS_PER_DEGREE_F F32_AT(0x8008ed50u)
#define DIRECTION_MAX F64_AT(0x8008ed60u)           /* 127 */
#define turn_unit F32_AT(0x8011c630u)               /* the same factor, kept in memory */

MATRIX void make_identity_matrix_f(Matrix m) {
    for (s32 line = 0; line < 4; ++line)
        for (s32 column = 0; column < 4; ++column) m[line][column] = line == column ? 1.0f : 0.0f;
}

MATRIX void matrix_to_fixed(Matrix m, FixedMatrix *out) {
    for (s32 line = 0; line < 4; ++line) {
        for (s32 pair = 0; pair < 2; ++pair) {
            const s32 right = (s32)(m[line][pair * 2 + 1] * 65536.0f);
            const s32 left = (s32)(m[line][pair * 2] * 65536.0f);
            out->whole[line][pair] = (left & 0xffff0000u) | (right >> 16 & 0xffff);
            out->fraction[line][pair] = (u32)left << 16 | (right & 0xffff);
        }
    }
}

MATRIX void matrix_from_fixed(Matrix m, const FixedMatrix *in) {
    for (s32 line = 0; line < 4; ++line) {
        for (s32 pair = 0; pair < 2; ++pair) {
            const u32 whole = in->whole[line][pair], fraction = in->fraction[line][pair];
            m[line][pair * 2] = (f32)(s32)((whole & 0xffff0000u) | fraction >> 16) / 65536.0f;
            m[line][pair * 2 + 1] = (f32)(s32)(whole << 16 | (fraction & 0xffff)) / 65536.0f;
        }
    }
}

MATRIX void make_identity_matrix(FixedMatrix *out) {
    Matrix m;
    make_identity_matrix_f(m);
    matrix_to_fixed(m, out);
}

static void scale_all(Matrix m, f32 scale) {
    for (s32 line = 0; line < 4; ++line)
        for (s32 column = 0; column < 4; ++column) m[line][column] *= scale;
}

MATRIX void make_scale_matrix_f(Matrix m, f32 x, f32 y, f32 z) {
    make_identity_matrix_f(m);
    m[0][0] = x;
    m[1][1] = y;
    m[2][2] = z;
    m[3][3] = 1.0f;
}

MATRIX void make_scale_matrix(FixedMatrix *out, f32 x, f32 y, f32 z) {
    Matrix m;
    make_scale_matrix_f(m, x, y, z);
    matrix_to_fixed(m, out);
}

MATRIX void make_move_matrix_f(Matrix m, f32 x, f32 y, f32 z) {
    make_identity_matrix_f(m);
    m[3][0] = x;
    m[3][1] = y;
    m[3][2] = z;
}

MATRIX void make_move_matrix(FixedMatrix *out, f32 x, f32 y, f32 z) {
    Matrix m;
    make_identity_matrix_f(m);
    m[3][0] = x;
    m[3][1] = y;
    m[3][2] = z;
    matrix_to_fixed(m, out);
}

/* Perspective view of `degrees` from top to bottom. `clip_scale`, when wanted,
 * is 2^17 / (near + far): it brings w of a visible point below 1. */
MATRIX void make_perspective_matrix_f(Matrix m, u16 *clip_scale, f32 degrees, f32 aspect, f32 near, f32 far, f32 scale) {
    make_identity_matrix_f(m);
    const f32 half = (f32)(degrees * RADIANS_PER_DEGREE) / 2.0f;
    const f32 half_cosine = cosine_of(half);
    const f32 cotangent = half_cosine / sine_of(half);
    const f32 sum = near + far;
    m[0][0] = cotangent / aspect;
    m[1][1] = cotangent;
    m[2][2] = sum / (near - far);
    m[2][3] = -1.0f;
    m[3][2] = 2.0f * near * far / (near - far);
    m[3][3] = 0.0f;
    scale_all(m, scale);
    if (!clip_scale) return;
    if ((f64)sum <= 2.0) {
        *clip_scale = 0xffff;
        return;
    }
    *clip_scale = (u16)(s32)(131072.0 / sum);
    if (*clip_scale == 0) *clip_scale = 1;
}

MATRIX void make_perspective_matrix(FixedMatrix *out, u16 *clip_scale, f32 degrees, f32 aspect, f32 near, f32 far, f32 scale) {
    Matrix m;
    make_perspective_matrix_f(m, clip_scale, degrees, aspect, near, far, scale);
    matrix_to_fixed(m, out);
}

/* Parallel view of a box. */
MATRIX void make_parallel_view_matrix_f(Matrix m, f32 left, f32 right, f32 bottom, f32 top, f32 near, f32 far, f32 scale) {
    make_identity_matrix_f(m);
    m[0][0] = 2.0f / (right - left);
    m[1][1] = 2.0f / (top - bottom);
    m[2][2] = -2.0f / (far - near);
    m[3][0] = -(right + left) / (right - left);
    m[3][1] = -(top + bottom) / (top - bottom);
    m[3][2] = -(far + near) / (far - near);
    m[3][3] = 1.0f;
    scale_all(m, scale);
}

MATRIX void make_parallel_view_matrix(FixedMatrix *out, f32 left, f32 right, f32 bottom, f32 top, f32 near, f32 far, f32 scale) {
    Matrix m;
    make_parallel_view_matrix_f(m, left, right, bottom, top, near, far, scale);
    matrix_to_fixed(m, out);
}

/* Turn about an axis. The factor for degrees goes through memory each time. */
MATRIX void make_turn_matrix_f(Matrix m, f32 degrees, f32 x, f32 y, f32 z) {
    turn_unit = RADIANS_PER_DEGREE_F;
    make_unit_vector(&x, &y, &z);
    const f32 radians = degrees * turn_unit;
    const f32 turn_sine = sine_of(radians);
    const f32 turn_cosine = cosine_of(radians);
    const f32 rest = 1.0f - turn_cosine;
    const f32 xy = x * y * rest, yz = y * z * rest, zx = z * x * rest;
    make_identity_matrix_f(m);
    m[0][0] = (1.0f - x * x) * turn_cosine + x * x;
    m[2][1] = yz - x * turn_sine;
    m[1][2] = x * turn_sine + yz;
    m[1][1] = (1.0f - y * y) * turn_cosine + y * y;
    m[2][0] = y * turn_sine + zx;
    m[0][2] = zx - y * turn_sine;
    m[2][2] = (1.0f - z * z) * turn_cosine + z * z;
    m[1][0] = xy - z * turn_sine;
    m[0][1] = z * turn_sine + xy;
}

MATRIX void make_turn_matrix(FixedMatrix *out, f32 degrees, f32 x, f32 y, f32 z) {
    Matrix m;
    make_turn_matrix_f(m, degrees, x, y, z);
    matrix_to_fixed(m, out);
}

/* Turns a list of turns into a list of matrices. */
MATRIX void make_turn_matrices(FixedMatrix *out, const Turn *turns, s32 count) {
    for (s32 i = 0; i < count; ++i, ++out)
        make_turn_matrix(out, turns[i].degrees, turns[i].x, turns[i].y, turns[i].z);
}

static f32 dot(Vector a, Vector b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static Vector cross(Vector a, Vector b) {
    return (Vector){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
/* Sets the length to 1, or to -1 to turn the vector round. */
static Vector with_length(Vector v, f64 length) {
    const f32 factor = (f32)(length / square_root(dot(v, v)));
    return (Vector){ v.x * factor, v.y * factor, v.z * factor };
}

/* The directions of a viewer at `eye`. The view looks along -z. */
typedef struct { Vector right, up, back; } View;
static View view_directions(Vector eye, Vector at, Vector up) {
    View view;
    view.back = with_length((Vector){ at.x - eye.x, at.y - eye.y, at.z - eye.z }, -1.0);
    view.right = with_length(cross(up, view.back), 1.0);
    view.up = with_length(cross(view.back, view.right), 1.0);
    return view;
}

static void store_view(Matrix m, const View *view, Vector eye) {
    const Vector *axes[3] = { &view->right, &view->up, &view->back };
    for (s32 axis = 0; axis < 3; ++axis) {
        m[0][axis] = axes[axis]->x;
        m[1][axis] = axes[axis]->y;
        m[2][axis] = axes[axis]->z;
        m[3][axis] = -dot(eye, *axes[axis]);
        m[axis][3] = 0.0f;
    }
    m[3][3] = 1.0f;
}

MATRIX void make_view_matrix_f(Matrix m, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y, f32 at_z,
                          f32 up_x, f32 up_y, f32 up_z) {
    const Vector eye = { eye_x, eye_y, eye_z };
    make_identity_matrix_f(m);
    const View view = view_directions(eye, (Vector){ at_x, at_y, at_z }, (Vector){ up_x, up_y, up_z });
    store_view(m, &view, eye);
}

MATRIX void make_view_matrix(FixedMatrix *out, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y, f32 at_z,
                          f32 up_x, f32 up_y, f32 up_z) {
    Matrix m;
    make_view_matrix_f(m, eye_x, eye_y, eye_z, at_x, at_y, at_z, up_x, up_y, up_z);
    matrix_to_fixed(m, out);
}

static s8 light_direction(f32 part) {
    const f64 scaled = part * 128.0;
    return (s8)(s32)(scaled < DIRECTION_MAX ? scaled : DIRECTION_MAX);
}
static void set_light(Light *light, Vector direction, u8 green) {
    light->direction[0] = light_direction(direction.x);
    light->direction[1] = light_direction(direction.y);
    light->direction[2] = light_direction(direction.z);
    light->color[0] = light->color_copy[0] = 0;
    light->color[1] = light->color_copy[1] = green;
    light->color[2] = light->color_copy[2] = 0;
    light->pad_3 = light->pad_7 = 0;
}

/* The same view, and its right and up directions as two lights. The microcode
 * uses them to place reflections. */
MATRIX void make_lit_view_matrix_f(Matrix m, Light *lights, f32 eye_x, f32 eye_y, f32 eye_z, f32 at_x, f32 at_y, f32 at_z,
                          f32 up_x, f32 up_y, f32 up_z) {
    const Vector eye = { eye_x, eye_y, eye_z };
    make_identity_matrix_f(m);
    const View view = view_directions(eye, (Vector){ at_x, at_y, at_z }, (Vector){ up_x, up_y, up_z });
    set_light(&lights[0], view.right, 0);
    set_light(&lights[1], view.up, 0x80);
    store_view(m, &view, eye);
}

MATRIX void make_lit_view_matrix(FixedMatrix *out, Light *lights, f32 eye_x, f32 eye_y, f32 eye_z,
                          f32 at_x, f32 at_y, f32 at_z, f32 up_x, f32 up_y, f32 up_z) {
    Matrix m;
    make_lit_view_matrix_f(m, lights, eye_x, eye_y, eye_z, at_x, at_y, at_z, up_x, up_y, up_z);
    matrix_to_fixed(m, out);
}
