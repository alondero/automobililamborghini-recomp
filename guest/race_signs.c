#include "display_list.h"

/* Recovered USA lap counters and road signs, runtime 0x80057864..0x80057A14
 * and 0x80058048..0x8005902C. The 2D dispatcher calls them on the game thread:
 *   func_80058464  lap and lap count, large, in the chrome font
 *   func_80058530  the same on one line, in the small font
 *   func_80058C48  arrow that warns of a curve
 *   func_80059564  sign that points to the pit lane
 * Evidence: docs/track-geometry-source.md. */

#define hud_text 0x801797e0u
#define word_lap U32_AT(0x8013e73cu)
#define SLASH_CHROME 0x8008e550u
#define SLASH_SMALL 0x8008e554u

void func_8004CCB4(u32 string, s32 x, s32 y, s32 centered);     /* chrome font */
void func_8004D468(u32 string, s32 x, s32 y, s32 centered);     /* small font */
void func_8004DB08(s32 value, s32 digits, s32 trim);            /* into hud_text */

/* Only the small one stops at the last lap. After it, this one counts on. */
__attribute__((noinline, section(".recomp_patch")))
void func_80058464(s32 lap, s32 x_argument, s32 y_argument) {
    const s16 x = (s16)x_argument, y = (s16)y_argument, below = (s16)(y + 15);
    func_8004CCB4(word_lap, x + 2, y, 1);
    func_8004DB08((s16)lap, 2, 1);
    func_8004CCB4(hud_text, x - 16, below, 1);
    func_8004CCB4(SLASH_CHROME, x, below, 1);
    func_8004DB08(lap_count, 2, 1);
    func_8004CCB4(hud_text, x + 16, below, 1);
}

__attribute__((noinline, section(".recomp_patch")))
void func_80058530(s32 lap_argument, s32 x_argument, s32 y_argument) {
    const s16 x = (s16)x_argument, y = (s16)y_argument;
    s16 lap = (s16)lap_argument;
    if (lap > lap_count) lap = lap_count;
    func_8004D468(word_lap, x, y, 1);
    func_8004DB08(lap, 2, 1);
    func_8004D468(hud_text, x + 24, y, 1);
    func_8004D468(SLASH_SMALL, x + 35, y, 1);
    func_8004DB08(lap_count, 2, 1);
    func_8004D468(hud_text, x + 48, y, 1);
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
    draw_command(0xba000c02u, 0x2000);
    draw_command(0xba001301u, 0);
    set_render_mode(0x0c184240u);
    draw_command(0xfc1197ffu, 0xfffffe38u);
    draw_command(0xfa000001u, color);
    set_palette_mode(0x8000);
}

/* Ten whole bits and two fraction bits. */
#define FIELD(value) ((u32)(value) & 0xfffu)
#define corner(x, y) (FIELD(x) << 12 | FIELD(y))
#define half_pair(high, low) (((u32)(high) & 0xffffu) << 16 | ((u32)(low) & 0xffffu))

static void draw_scaled(u32 left, u32 top, u32 right, u32 bottom, u32 texture_start, s32 step_x, s32 step_y) {
    draw_command(0xe4000000u | corner(right, bottom), corner(left, top));
    draw_command(0xb4000000u, texture_start);
    draw_command(0xb3000000u, half_pair(step_x, step_y));
}

/* The arrow stands above y and leans a tenth of its size away from the curve. */
__attribute__((noinline, section(".recomp_patch")))
void func_80058C48(s32 kind_argument, s32 x_argument, s32 y_argument, f32 scale) {
    const s16 kind = (s16)kind_argument;
    const f32 size = (f32)((f64)scale * (ARROW_PIXELS * 4.0));      /* quarter pixels */
    const f32 lean = (f32)((f64)scale * 16.0);
    set_sign_mode(0xb0b0b0aau);

    draw_command(0xfd100000u, curve_arrows[kind].palette);
    tile_sync();
    draw_command(0xf5000100u, 0x07000000u);
    load_sync();
    draw_command(0xf0000000u, 0x073fc000u);
    pipe_sync();
    draw_command(0xfd500000u, curve_arrows[kind].texture);
    draw_command(0xf5500000u, 0x07098260u);
    load_sync();
    draw_command(0xf3000000u, 0x0731f19au);
    pipe_sync();
    draw_command(0xf5480a00u, 0x00098260u);
    draw_command(0xf2000000u, 0x0009c09cu);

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
void func_80059564(s32 side_argument, s32 x_argument, s32 spread_argument, s32 y_argument, f32 scale) {
    const s16 side = (s16)side_argument, spread = (s16)spread_argument;
    const f32 size = (f32)((f64)scale * (SIGN_PIXELS * 4.0));
    const s32 middle = (s16)x_argument + (side == 0 ? -spread : spread);
    const s16 x = (s16)((middle - SIGN_PIXELS / 2) << 2);
    const s16 y = (s16)(((s16)y_argument - SIGN_PIXELS) << 2);
    set_sign_mode(0xb0b0b0beu);

    load_palette(0, pit_signs[side].palette);
    draw_command(0xfd500000u, pit_signs[side].texture);
    draw_command(0xf5500000u, 0x07014050u);
    load_sync();
    draw_command(0xf3000000u, 0x070ff400u);
    pipe_sync();
    draw_command(0xf5400400u, 0x00014050u);
    draw_command(0xf2000000u, 0x0007c07cu);

    scratch = (s16)(s32)(1024.0f / scale);
    draw_scaled((u32)x, (u32)y, (u32)to_unsigned((f32)x + size), (u32)to_unsigned((f32)y + size),
                0, scratch, scratch);
}
