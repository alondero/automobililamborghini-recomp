#include "display_list.h"
#include "race_text.h"

/* Recovered USA lap counters and road signs, runtime 0x80057864..0x80057A14
 * and 0x80058048..0x8005902C. The 2D dispatcher calls them on the game thread:
 *   draw_chrome_lap_counter  lap and lap count, large, in the chrome font
 *   draw_small_lap_counter  the same on one line, in the small font
 *   draw_curve_arrow  arrow that warns of a curve
 *   draw_pit_lane_sign  sign that points to the pit lane
 * Evidence: docs/track-geometry-source.md. */

#define hud_text ((u32)text_buffer)
#define SLASH_CHROME 0x8008e550u
#define SLASH_SMALL 0x8008e554u

/* Only the small one stops at the last lap. After it, this one counts on. */
__attribute__((noinline, section(".recomp_patch")))
void draw_chrome_lap_counter(s32 lap, s32 x_argument, s32 y_argument) {
    const s16 x = (s16)x_argument, y = (s16)y_argument, below = (s16)(y + 15);
    draw_chrome_text(small_words[SMALL_LAP], x + 2, y, 1);
    write_number((s16)lap, 2, 1);
    draw_chrome_text(hud_text, x - 16, below, 1);
    draw_chrome_text(SLASH_CHROME, x, below, 1);
    write_number(lap_count, 2, 1);
    draw_chrome_text(hud_text, x + 16, below, 1);
}

__attribute__((noinline, section(".recomp_patch")))
void draw_small_lap_counter(s32 lap_argument, s32 x_argument, s32 y_argument) {
    const s16 x = (s16)x_argument, y = (s16)y_argument;
    s16 lap = (s16)lap_argument;
    if (lap > lap_count) lap = lap_count;
    draw_small_text(small_words[SMALL_LAP], x, y, 1);
    write_number(lap, 2, 1);
    draw_small_text(hud_text, x + 24, y, 1);
    draw_small_text(SLASH_SMALL, x + 35, y, 1);
    write_number(lap_count, 2, 1);
    draw_small_text(hud_text, x + 48, y, 1);
}

typedef struct {
    u32 texture, palette;
} Picture;
#define pit_signs ((const Picture *)0x80166f08u)        /* arrow to the left, to the right */
/* Gentle, medium and sharp curves to the right, then the same three again for
 * the left. All six pictures bend to the right. */
#define curve_arrows ((const Picture *)0x80166f18u)
#define FIRST_LEFT_CURVE 3

#define ARROW_PIXELS 40
#define SIGN_PIXELS 32

/* A see-through picture with a palette, scaled smoothly. */
static void set_sign_mode(u32 color) {
    pipe_sync();
    draw_command(SET_TEXTURE_FILTER, FILTER_SMOOTH);
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);
    set_render_mode(0x0c184240u);
    draw_command(SET_COMBINE | 0x1197ff, 0xfffffe38u);
    draw_command(SET_PRIMITIVE_COLOR | 0x1, color);
    set_palette_mode(0x8000);
}

/* Ten whole bits and two fraction bits. */
#define FIELD(value) ((u32)(value) & 0xfffu)
#define corner(x, y) (FIELD(x) << 12 | FIELD(y))
#define half_pair(high, low) (((u32)(high) & 0xffffu) << 16 | ((u32)(low) & 0xffffu))

static void draw_scaled(u32 left, u32 top, u32 right, u32 bottom, u32 texture_start, s32 step_x, s32 step_y) {
    draw_command(TEXTURED_RECTANGLE | corner(right, bottom), corner(left, top));
    draw_command(RECTANGLE_TEXEL, texture_start);
    draw_command(RECTANGLE_STEP, half_pair(step_x, step_y));
}

/* The arrow stands above y and leans a tenth of its size away from the curve. */
__attribute__((noinline, section(".recomp_patch")))
void draw_curve_arrow(s32 kind_argument, s32 x_argument, s32 y_argument, f32 scale) {
    const s16 seen = (s16)kind_argument;
    const s16 kind = !lambo_is_mirrored() ? seen
        : (s16)(seen < FIRST_LEFT_CURVE ? seen + FIRST_LEFT_CURVE : seen - FIRST_LEFT_CURVE);
    const f32 size = (f32)((f64)scale * (ARROW_PIXELS * 4.0));      /* quarter pixels */
    const f32 lean = (f32)((f64)scale * 16.0);
    set_sign_mode(0xb0b0b0aau);

    draw_command(SET_PICTURE | PIXELS_COLOR_16, curve_arrows[kind].palette);
    tile_sync();
    draw_command(SET_TILE | TILE_PALETTES, 0x07000000u);
    load_sync();
    draw_command(LOAD_PALETTE, 0x073fc000u);
    pipe_sync();
    draw_command(SET_PICTURE | PIXELS_PALETTE_16, curve_arrows[kind].texture);
    draw_command(SET_TILE | PIXELS_PALETTE_16, 0x07098260u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x0731f19au);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_PALETTE_8 | TILE_LINE(5), 0x00098260u);
    draw_command(SET_TILE_SIZE, 0x0009c09cu);

    scratch = (s16)(s32)(1024.0f / scale);      /* texels for each pixel */
    s16 x = (s16)(x_argument << 2);
    const s16 y = (s16)(((s16)y_argument - ARROW_PIXELS) << 2);
    if (kind < FIRST_LEFT_CURVE) {
        x = (s16)(s32)((f32)x - lean);
        draw_scaled((u32)x, (u32)y, (u32)to_unsigned((f32)x + size), (u32)to_unsigned((f32)y + size),
                    0, scratch, scratch);
    } else {
        /* Mirrored: from the last texel of a row back to the first. */
        x = (s16)(s32)((f32)x + lean);
        draw_scaled((u32)to_unsigned((f32)x - size), (u32)y, (u32)x, (u32)to_unsigned((f32)y + size),
                    half_pair((ARROW_PIXELS - 1) << 5, 0), -scratch, scratch);
    }
}

/* `spread` is the distance of the sign from x, to the left for side 0. */
__attribute__((noinline, section(".recomp_patch")))
void draw_pit_lane_sign(s32 side_argument, s32 x_argument, s32 spread_argument, s32 y_argument, f32 scale) {
    const s16 side = (s16)(lambo_is_mirrored() ? side_argument ^ 1 : side_argument), spread = (s16)spread_argument;
    const f32 size = (f32)((f64)scale * (SIGN_PIXELS * 4.0));
    const s32 middle = (s16)x_argument + (side == 0 ? -spread : spread);
    const s16 x = (s16)((middle - SIGN_PIXELS / 2) << 2);
    const s16 y = (s16)(((s16)y_argument - SIGN_PIXELS) << 2);
    set_sign_mode(0xb0b0b0beu);

    load_palette(0, pit_signs[side].palette);
    draw_command(SET_PICTURE | PIXELS_PALETTE_16, pit_signs[side].texture);
    draw_command(SET_TILE | PIXELS_PALETTE_16, 0x07014050u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x070ff400u);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(2), 0x00014050u);
    draw_command(SET_TILE_SIZE, 0x0007c07cu);

    scratch = (s16)(s32)(1024.0f / scale);
    draw_scaled((u32)x, (u32)y, (u32)to_unsigned((f32)x + size), (u32)to_unsigned((f32)y + size),
                0, scratch, scratch);
}
