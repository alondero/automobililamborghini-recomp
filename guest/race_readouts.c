#include "display_list.h"
#include "hud_decimal.h"

/* Recovered USA race readouts, drawn on the game thread by the 2D dispatcher
 * at a pixel position.
 *   func_800583B8  runtime 0x800577B8  place and field size
 *   func_80058614  runtime 0x80057A14  speed and its unit
 *   func_80058770  runtime 0x80057B70  gear, and the shift gate
 * Evidence and contracts: docs/race-helpers-source.md. */

#define hud_text ((s8 *)0x801797e0u)
#define position_label U32_AT(0x8013e720u)
#define kmh_label U32_AT(0x8013e734u)
#define mph_label U32_AT(0x8013e738u)
#define show_mph S16_AT(0x800ce802u)
#define MPH_PER_KMH F64_AT(0x8008e5e8u)     /* 0.621 */

void func_8004CCB4(u32 string, s32 x, s32 y, s32 flag);
void func_8004D468(u32 string, s32 x, s32 y, s32 flag);
void func_8004DB08(s32 value, s32 digits, s32 flag);    /* into hud_text */

__attribute__((section(".recomp_patch")))
void func_800583B8(s32 place, s32 x, s32 y) {
    func_8004CCB4(position_label, (s16)x, (s16)y, 1);
    s8 *end = hud_decimal(hud_text, (s16)place);
    *end = '/';
    hud_decimal(end + 1, field_size);
    func_8004CCB4((u32)hud_text, (s16)x, (s16)y + 15, 1);
}

__attribute__((section(".recomp_patch")))
void func_80058614(s32 channel, s32 x, s32 y) {
    const s32 speed = vehicles[vehicle_of_channel[(s16)channel]].speed;
    if (show_mph) {
        func_8004DB08((s32)((f64)(f32)speed * MPH_PER_KMH), 3, 0);
        func_8004D468((u32)hud_text, (s16)x, (s16)y, 0);
        func_8004D468(mph_label, (s16)x + 42, (s16)y, 1);
    } else {
        func_8004DB08(speed, 3, 0);
        func_8004D468((u32)hud_text, (s16)x, (s16)y, 0);
        func_8004D468(kmh_label, (s16)x + 42, (s16)y, 1);
    }
}

/* Rectangle corners are 10.2 fixed point. */
#define CORNER(x, y) (((u32)((x) * 4) & 0xfffu) << 12 | ((u32)((y) * 4) & 0xfffu))

__attribute__((section(".recomp_patch")))
void func_80058770(s32 channel_argument, s32 x_argument, s32 y_argument) {
    const s16 channel = (s16)channel_argument, x = (s16)x_argument, y = (s16)y_argument;
    scratch = vehicles[vehicle_of_channel[channel]].gear;
    if (scratch != 0) {
        func_8004DB08(scratch, 1, 1);
    } else {
        hud_text[0] = 'N';
        hud_text[1] = 0;
    }
    func_8004D468((u32)hud_text, x, y, 1);

    /* Load the palette at 0x801651B0 and the gate texture at 0x80165028. */
    draw_command(0xe7000000u, 0);
    draw_command(0xfd100000u, 0x801651b0u);
    draw_command(0xe8000000u, 0);
    draw_command(0xf5000100u, 0x07000000u);
    draw_command(0xe6000000u, 0);
    draw_command(0xf0000000u, 0x0703c000u);
    draw_command(0xe7000000u, 0);
    draw_command(0xfd500000u, 0x80165028u);
    draw_command(0xf5500000u, 0x07050170u);
    draw_command(0xe6000000u, 0);
    draw_command(0xf3000000u, 0x070bf156u);
    draw_command(0xe7000000u, 0);
    draw_command(0xf5400c00u, 0x00050170u);
    draw_command(0xf2000000u, 0x0017c01cu);

    scratch = vehicles[vehicle_of_channel[channel]].gear;
    if (scratch == 0) return;
    scratch -= 1;
    if (scratch >= 4) scratch = 3;
    draw_command(0xe4000000u | CORNER(x + 25, y + 7), CORNER(x + 5, y - 1));
    draw_command(0xb4000000u, (u32)(scratch * 0x300) << 16);  /* eight texture rows a gear */
    draw_command(0xb3000000u, 0x04000400u);
}
