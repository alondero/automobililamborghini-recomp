#include "display_list.h"

/* Recovered USA smoke drawing, func_8000F068, runtime 0x8000E468..0x8000F6D8
 * (ROM 0xF068..0x102D8). The view loop calls it for two of the linked lists of
 * puffs. Each puff in view is one textured square, turned to the camera,
 * scaled and moved to its place.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define EMITTER 0x8000e468u
#define NONE (-1)

typedef struct {
    u8 unknown_00[4];
    s16 next;
    u8 unknown_06[4];
    s16 life;               /* -1 ends the list early */
    u8 unknown_0c[6];
    s16 image;
    u8 unknown_14[4];
    u32 palette;
    s32 x, y, z;
    u8 unknown_28[0x0c];
    f32 scale[3];
} Puff;
_Static_assert(sizeof(Puff) == 0x40, "Puff stride");
_Static_assert(__builtin_offsetof(Puff, palette) == 0x18, "Puff palette");
_Static_assert(__builtin_offsetof(Puff, scale) == 0x34, "Puff scale");
#define puffs(list) ((const Puff *)(0x800a4860u + (u32)((s32)(list) * 0x780)))
#define newest_puff used_links                  /* by list */

/* A texture as the RDP commands describe it. */
typedef struct {
    u32 address;
    s16 format, size, load_size;
    s16 width, height;
    s16 texels, step;       /* of the block load */
    s16 line;
    s16 wrap_s, wrap_t, mask_s, mask_t, shift_s, shift_t;
} Image;
_Static_assert(sizeof(Image) == 0x20, "Image stride");
#define images ((const Image *)0x8013aeb0u)
#define FORMAT_PALETTE 2
#define LONGEST_LOAD 2047
#define SQUARE_VERTICES 0x8011f750u

typedef union {
    s16 whole[16];
    u16 part[32];           /* the fractions start at 16 */
} Matrix;
_Static_assert(sizeof(Matrix) == 0x40, "Matrix stride");

#define puff_index scratch_vehicle
#define view_matrix hits
#define BEHIND 1000.0f                          /* the cone starts behind the camera */
#define FARTHEST F32_AT(0x8008d8d0u)            /* 6000 */
#define NEAREST F32_AT(0x8008d8d4u)             /* 1350 */
#define VIEW_CONE F64_AT(0x8008d8d8u)           /* 0.3 */
#define SCALE_X F64_AT(0x8008d8e0u)             /* 0.01 */
#define SCALE_Y F64_AT(0x8008d8e8u)             /* 0.01 */
#define SCALE_Z F64_AT(0x8008d8f0u)             /* 0.01 */
#define puff_scale(axis) F64_AT(0x8008d8f8u + (u32)(axis) * 8u)     /* 0.01 each */

static u32 tile_options(const Image *image) {
    return (u32)(image->wrap_t & 3) << 18 | (u32)(image->mask_t & 15) << 14 |
           (u32)(image->shift_t & 15) << 10 | (u32)(image->wrap_s & 3) << 8 |
           (u32)(image->mask_s & 15) << 4 | (u32)(image->shift_s & 15);
}

static void load_image(const Image *image, u32 palette) {
    pipe_sync();
    if (image->format == FORMAT_PALETTE) {
        load_palette(0, palette);
        set_palette_mode(0x8000u);
    } else {
        set_palette_mode(0);
    }
    const u32 load_format = (u32)(image->format & 7) << 21 | (u32)(image->load_size & 3) << 19;
    draw_command(0xfd000000u | load_format, image->address);
    draw_command(0xf5000000u | load_format, 0x07000000u | tile_options(image));
    load_sync();
    const s32 last = image->texels < LONGEST_LOAD ? image->texels : LONGEST_LOAD;
    draw_command(0xf3000000u, 0x07000000u | (u32)(last & 0xfff) << 12 | (u32)(image->step & 0xfff));
    pipe_sync();
    draw_command(0xf5000000u | (u32)(image->format & 7) << 21 | (u32)(image->size & 3) << 19 |
                 (u32)(image->line & 0x1ff) << 9, tile_options(image));
    draw_command(0xf2000000u, ((u32)((image->width - 1) * 4) & 0xfff) << 12 |
                              ((u32)((image->height - 1) * 4) & 0xfff));
}

/* Scales one column of the 16.16 matrix. */
static void scale_column(Matrix *matrix, const Puff *puff, s32 axis) {
    work = (f32)((f64)puff->scale[axis] * puff_scale(axis));
    for (s32 i = axis; i < 12; i += 4) {
        s32 value = (s32)((u32)matrix->whole[i] << 16 | matrix->part[16 + i]);
        value = (s32)((f32)value * work);
        matrix->whole[i] = (s16)(value >> 16);
        matrix->part[16 + i] = (u16)value;
    }
}

static void draw_puff(const Puff *puff, s16 *loaded) {
    const u32 matrix = matrix_at(matrix_index);
    func_80075278(matrix, (f32)((f64)puff->x * SCALE_X), (f32)((f64)puff->y * SCALE_Y),
                  (f32)((f64)puff->z * SCALE_Z));
    draw_command(PUSH_LOAD_MATRIX, rsp_address(matrix));
    for (s32 axis = 0; axis < 3; ++axis) scale_column((Matrix *)matrix, puff, axis);
    ++matrix_index;
    draw_command(MULTIPLY_MATRIX, matrix_physical(view_matrix));
    row = puff->image;
    if (row != *loaded) {
        *loaded = row;
        load_image(&images[row], puff->palette);
    }
    draw_command(LOAD_FOUR_VERTICES, SQUARE_VERTICES);
    draw_square();
}

static void draw_list(s32 list) {
    s16 loaded = NONE;
    puff_index = newest_puff[list];
    if (puff_index == NONE) return;
    const f32 eye_x = camera_x[viewport] - camera_forward_x[viewport] * BEHIND;
    const f32 eye_z = camera_z[viewport] - camera_forward_z[viewport] * BEHIND;
    func_80076024(matrix_at(matrix_index), (f32)camera_bearing[viewport], 0.0f, 1.0f, 0.0f);
    view_matrix = matrix_index;
    ++matrix_index;
    pipe_sync();
    clear_geometry(0x00023200u);
    set_geometry(0x00010005u);
    set_render_mode(0xc8104b50u);
    set_combine(0xfffcf238u);
    draw_command(0xbb000001u, 0xffffffffu);
    while (puff_index != NONE) {
        const Puff *const puff = &puffs(list)[puff_index];
        if (puff->life == -1) return;
        delta_x = (f32)puff->x - eye_x;
        delta_z = (f32)puff->z - eye_z;
        reach = square_root(delta_x * delta_x + delta_z * delta_z);
        cosine = (camera_forward_z[viewport] * delta_z + delta_x * camera_forward_x[viewport]) / reach;
        if (reach < FARTHEST && NEAREST < reach && VIEW_CONE < (f64)cosine) draw_puff(puff, &loaded);
        puff_index = puff->next;
    }
}

__attribute__((section(".recomp_patch")))
void func_8000F068(s32 list) {
    lambo_emitter_begin(EMITTER);
    draw_list((s16)list);
    lambo_emitter_end(EMITTER);
}
