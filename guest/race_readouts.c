#include "display_list.h"
#include "hud_decimal.h"

/* Recovered USA race readouts, drawn on the game thread by the 2D dispatcher
 * at a pixel position.
 *   draw_place_readout  runtime 0x800577B8  place and field size
 *   draw_speed_readout  runtime 0x80057A14  speed and its unit
 *   draw_gear_readout  runtime 0x80057B70  gear, and the shift gate
 * Evidence and contracts: docs/race-helpers-source.md. */

#define position_label U32_AT(0x8013e720u)
#define kmh_label U32_AT(0x8013e734u)
#define mph_label U32_AT(0x8013e738u)
#define MPH_PER_KMH F64_AT(0x8008e5e8u)     /* 0.621 */

__attribute__((section(".recomp_patch")))
void draw_place_readout(s32 place, s32 x, s32 y) {
    draw_chrome_text(position_label, (s16)x, (s16)y, 1);
    s8 *end = hud_decimal(text_buffer_signed, (s16)place);
    *end = '/';
    hud_decimal(end + 1, field_size);
    draw_chrome_text((u32)text_buffer_signed, (s16)x, (s16)y + 15, 1);
}

__attribute__((section(".recomp_patch")))
void draw_speed_readout(s32 channel, s32 x, s32 y) {
    const s32 speed = vehicles[vehicle_of_channel[(s16)channel]].speed;
    if (show_mph) {
        write_number((s32)((f64)(f32)speed * MPH_PER_KMH), 3, 0);
        draw_small_text((u32)text_buffer_signed, (s16)x, (s16)y, 0);
        draw_small_text(mph_label, (s16)x + 42, (s16)y, 1);
    } else {
        write_number(speed, 3, 0);
        draw_small_text((u32)text_buffer_signed, (s16)x, (s16)y, 0);
        draw_small_text(kmh_label, (s16)x + 42, (s16)y, 1);
    }
}

/* Rectangle corners are 10.2 fixed point. */
#define CORNER(x, y) (((u32)((x) * 4) & 0xfffu) << 12 | ((u32)((y) * 4) & 0xfffu))

__attribute__((section(".recomp_patch")))
void draw_gear_readout(s32 channel_argument, s32 x_argument, s32 y_argument) {
    const s16 channel = (s16)channel_argument, x = (s16)x_argument, y = (s16)y_argument;
    scratch = vehicles[vehicle_of_channel[channel]].gear;
    if (scratch != 0) {
        write_number(scratch, 1, 1);
    } else {
        text_buffer_signed[0] = 'N';
        text_buffer_signed[1] = 0;
    }
    draw_small_text((u32)text_buffer_signed, x, y, 1);

    /* Load the shift gates and their palette. */
    draw_command(PIPE_SYNC, 0);
    draw_command(SET_PICTURE | PIXELS_COLOR_16, GEAR_GATE_PALETTE);
    draw_command(TILE_SYNC, 0);
    draw_command(SET_TILE | TILE_PALETTES, 0x07000000u);
    draw_command(LOAD_SYNC, 0);
    draw_command(LOAD_PALETTE, 0x0703c000u);
    draw_command(PIPE_SYNC, 0);
    draw_command(SET_PICTURE | PIXELS_PALETTE_16, GEAR_GATE);
    draw_command(SET_TILE | PIXELS_PALETTE_16, 0x07050170u);
    draw_command(LOAD_SYNC, 0);
    draw_command(LOAD_BLOCK, 0x070bf156u);
    draw_command(PIPE_SYNC, 0);
    draw_command(SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(6), 0x00050170u);
    draw_command(SET_TILE_SIZE, 0x0017c01cu);

    scratch = vehicles[vehicle_of_channel[channel]].gear;
    if (scratch == 0) return;
    scratch -= 1;
    if (scratch >= 4) scratch = 3;
    draw_command(TEXTURED_RECTANGLE | CORNER(x + 25, y + 7), CORNER(x + 5, y - 1));
    draw_command(RECTANGLE_TEXEL, (u32)(scratch * 0x300) << 16);  /* eight texture rows a gear */
    draw_command(RECTANGLE_STEP, ONE_TEXEL_PER_PIXEL);
}
