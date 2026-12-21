#include "hud_dispatch.h"

/* Recovered USA per-frame 2D dispatcher, runtime 0x8004FC60..0x80053A4C
 * (ROM 0x50860..0x5464C). It runs on the game thread after the 3D scene has
 * been emitted. It selects a layout from the race mode and player count,
 * calls the 2D emitters in their original order, appends display-list
 * commands through the shared cursor, advances the message timers, runs the
 * in-race menu, and advances the opening counter. Helper emitters stay outgoing
 * calls. Port presentation enters only through lambo_hud_anchor(), the
 * blue-strip query and the expanded-field rank text below; see
 * docs/hud-dispatch-source.md. */

#define G_DL 0x06000000u
#define D_80166FF0 0x80166ff0u
#define BLUE_STRIP_DL 0x80167170u

static void hud_gfx(u32 w0, u32 w1) {
    u32 *command = (u32 *)display_list_cursor;
    display_list_cursor = (u32)(command + 2);
    command[0] = w0;
    command[1] = w1;
}

/* Three consecutive halfwords handed to func_8005464C. */
static void hud_triple(u32 address) {
    func_8005464C(S16_AT(address), S16_AT(address + 2), S16_AT(address + 4));
}

/* The decorative strip keeps its command slot so neighbouring commands do
 * not move; the host setting turns the call into a no-op command. */
static void hud_blue_strip(void) {
    u32 *command = (u32 *)display_list_cursor;
    display_list_cursor = (u32)(command + 2);
    command[0] = G_DL;
    command[1] = BLUE_STRIP_DL;
    if (lambo_hud_blue_bar_removed()) {
        command[0] = 0;
        command[1] = 0;
    }
}

/* Expanded race fields: the retail single character becomes a decimal
 * string. Places 0..9 produce the retail bytes. docs/race-fields.md. */
static void hud_place_text(s32 place) {
    s8 digits[6];
    u32 magnitude = place < 0 ? (u32)-place : (u32)place;
    s32 count = 0;
    s32 at = 0;
    do {
        digits[count++] = (s8)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude != 0);
    if (place < 0) hud_text(at++) = '-';
    while (count != 0) hud_text(at++) = digits[--count];
    hud_text(at) = 0;
}

/* Two-digit places need room: the port moves the number left and its
 * ordinal suffix right by 20 pixels. */
static s32 hud_place_is_wide(void) {
    return racer_s16(1, 0x06) >= 10;
}

static void hud_place_suffix_position(void) {
    s16 suffix = (s16)(racer_s16(1, 0x06) - 1);
    D_80098830 = suffix;
    if (suffix >= 4) D_80098830 = 3;
    if (D_80098830 != 0) D_800986F8 = 0x90;
    else D_800986F8 = 0x86;
    if (hud_place_is_wide()) D_800986F8 += 20;
}

static void hud_speedometer(s32 player, s32 x, s32 y, s32 body_slot) {
    u32 vehicle;
    D_8009869C = BODY_OF(body_slot);
    D_800986E8 = (s16)U16_AT(VEHICLE(D_8009869C) + 0x12);
    vehicle = VEHICLE(D_8009869C);
    func_80056318(player, x, y, (f32)S32_AT(vehicle + VEHICLE_SPEED), (f32)S16_AT(vehicle + 0x9e),
        (f32)S16_AT(0x8013e0f2u + (u32)((s32)D_800986E8 * 0x34)), S16_AT(vehicle + 0xa8));
}

static void hud_message(s32 slot, s32 x, s32 y, f32 scale) {
    s16 message = D_800986B0(slot);
    D_80098830 = message;
    if (message != 0) func_8004C070(string_at(LARGE_STRINGS, D_80098830), x, y, scale, 0xff);
}

/* One-player sequence shown while racer 1 field +0x02 is 1. Step
 * 0x80098718 selects a scaled string, then the place with its suffix, then
 * the settled place with two formatted time rows. */
static void hud_place_sequence(void) {
    s16 step = D_80098718;
    if (step == 0) {
        D_80098728 += 1;
        if (D_80098728 >= 0x1e) {
            D_80098718 += 1;
            D_80098728 = 0;
        }
        D_800CE790 = (f32)((f64)(f32)D_80098728 * F64_AT(0x8008e560u) + 0.5);
        if (F64_AT(0x8008e568u) < (f64)D_800CE790) {
            D_80098830 = (s16)(s32)(F64_AT(0x8008e580u) -
                ((f64)D_800CE790 - F64_AT(0x8008e570u)) * F64_AT(0x8008e578u));
        } else {
            D_80098830 = 0xff;
        }
        if (racer_s16(1, 0x06) == 1) {
            func_8004C070(large_string(0x18), 0xa0, 0x3c, D_800CE790, D_80098830);
        } else {
            func_8004C070(large_string(0x20), 0xa0, 0x3c, D_800CE790, D_80098830);
        }
    } else if (step == 1) {
        s16 place;
        D_80098728 += 2;
        if (D_80098728 >= 0x14) D_80098718 += 1;
        D_800CE790 = (f32)(3.0 - (f64)(f32)D_80098728 * F64_AT(0x8008e588u));
        if (2.25 < (f64)D_800CE790) {
            D_80098830 = (s16)(s32)(F64_AT(0x8008e590u) - ((f64)D_800CE790 - 2.25) * 256.0);
        } else {
            D_80098830 = 0xff;
        }
        place = racer_s16(current_channel, 0x06);
        hud_text(0) = (s8)(place + 0x30);
        hud_text(1) = 0;
        hud_place_text(place);
        func_8004C070(HUD_TEXT, hud_place_is_wide() ? 0x50 : 0x64, 0x3c, D_800CE790, D_80098830);
        hud_place_suffix_position();
        func_8004C070(string_at(0x8013e70cu, D_80098830), D_800986F8,
            0x28 - (0x14 - D_80098728) * 4, 1.0f, 0xff);
        func_8004C070(large_string(0x60), (0x14 - D_80098728) * 8 + 0xd2, 0x50, 1.0f, 0xff);
    } else if (step == 2) {
        s16 place = racer_s16(1, 0x06);
        hud_text(0) = (s8)(place + 0x30);
        hud_text(1) = 0;
        hud_place_text(place);
        func_8004C070(HUD_TEXT, hud_place_is_wide() ? 0x50 : 0x64, 0x3c, 2.0f, 0xff);
        hud_place_suffix_position();
        func_8004C070(string_at(0x8013e70cu, D_80098830), D_800986F8, 0x32, 1.0f, 0xff);
        func_8004C070(large_string(0x60), 0xd2, 0x46, 1.0f, 0xff);
        hud_gfx(G_DL, D_80166FF0);
        hud_triple(0x80098caau + (u32)((s32)current_channel * 8));
        func_8004D468(small_string(0x58), 0x74, 0xbe, 1);
        func_8004D468(HUD_TEXT, 0xcc, 0xbe, 1);
        hud_triple(0x800987f2u + (u32)((s32)current_channel * 8));
        func_8004D468(small_string(0x84), 0x74, 0xd2, 1);
        func_8004D468(HUD_TEXT, 0xc4, 0xd2, 1);
    }
}

/* Time-trial top row: previous laps on the left, record and best lap on
 * the right. */
static void hud_time_trial_row(void) {
    s16 lap;
    hud_gfx(G_DL, D_80166FF0);
    lambo_hud_anchor(HUD_ANCHOR_PIN_LEFT);
    func_8004D468(small_string(0x64), 0x3c, 0x14, 1);
    lap = racer_s16(current_channel, RACER_LAP);
    D_80098730 = lap;
    if (lap >= 2) {
        s16 next;
        D_800986D8 = 1;
        do {
            D_80098830 = (s16)(D_800986D8 * 10 + 0x15);
            hud_text(0) = 0x2d;
            hud_text(1) = (s8)(D_800986D8 + 0x30);
            hud_text(2) = 0x3a;
            hud_text(3) = 0;
            func_8004D468(HUD_TEXT, 0x1a, D_80098830, 1);
            hud_triple(0x800988dau + (u32)((s32)D_80098730 * 8));
            func_8004D468(HUD_TEXT, 0x46, D_80098830, 1);
            next = (s16)(D_80098730 - 1);
            D_80098730 = next;
            if (next < 2) break;
            next = (s16)(D_800986D8 + 1);
            D_800986D8 = next;
        } while (next < 5);
    } else {
        hud_text(0) = 0x2d;
        hud_text(1) = 0x31;
        hud_text(2) = 0x3a;
        hud_text(3) = 0;
        func_8004D468(HUD_TEXT, 0x1a, 0x1f, 1);
        func_8005464C(0x3c, 0, 0);
        func_8004D468(HUD_TEXT, 0x46, 0x1f, 1);
    }
    lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
    func_8004D468(small_string(0x68), 0x104, 0x14, 1);
    hud_triple(0x8009883au);
    func_8004D468(HUD_TEXT, 0x104, 0x1f, 1);
    func_8004D468(small_string(0x10), 0x104, 0x30, 1);
    hud_triple(0x800987fau);
    func_8004D468(HUD_TEXT, 0x104, 0x3b, 1);
}

static void hud_one_player(void) {
    if (racer_s16(1, 0x02) == 1) {
        hud_place_sequence();
        return;
    }
    hud_blue_strip();
    if (racer_s16(1, 0x50) == 0) {
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        hud_speedometer(0, 0xdc, 0x98, 1);
    }
    lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    if (race_mode != 0) {
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        func_800583B8(racer_s16(1, RACER_RANK), 0x118, 0x13);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        lambo_hud_anchor(HUD_ANCHOR_PIN_LEFT);
        func_80058464(racer_s16(1, RACER_LAP), 0x28, 0x13);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    } else {
        hud_time_trial_row();
    }
    lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    if (race_mode != 1) {
        hud_gfx(G_DL, D_80166FF0);
        func_8004D468(small_string(0x08), 0xa0, 0x14, 1);
        hud_triple(0x8009876au);
        func_8004D468(HUD_TEXT, 0x81, 0x1f, 0);
        if (D_800987E8(0) != 0 && race_mode != 0) {
            hud_triple(0x800987aau);
            func_8004D468(small_string(0x0c), 0x30, 0x48, 1);
            func_8004D468(HUD_TEXT, 0x30, 0x52, 1);
            hud_triple(0x800987fau);
            func_8004D468(small_string(0x10), 0x110, 0x48, 1);
            func_8004D468(HUD_TEXT, 0x110, 0x52, 1);
        }
    } else {
        func_8004CCB4(small_string(0x04), 0xa0, 0x13, 1);
        func_8004DB08(D_800CE76E, 3, 1);
        func_8004CCB4(HUD_TEXT, 0xa0, 0x22, 1);
    }
    hud_message(0, 0xa0, 0x32, 1.0f);
    if (racer_s16(1, 0x02) != 1) {
        if (D_800986E0(0) != 0) {
            D_800986E0(0) -= 1;
            func_80058C48(D_800986D0(0), 0xa0, 0x70, 1.0f);
        }
        if (D_80098700 != 0 && D_800CE7B0 != 0) {
            D_80098700 -= 1;
            func_80059564(D_800986F0, 0xa0, 0x70, 0x70, F32_AT(0x8008e558u));
        }
    }
    if (racer_s16(1, 0x50) == 0) {
        u32 vehicle = VEHICLE(BODY_OF(1));
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_PIN);
        func_80054FFC(56.0f, 188.0f, U32_AT(vehicle + 0x40), U32_AT(vehicle + 0x44), 1.0f, 1);
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_RESET);
    } else {
        func_800717E0(0);
        hud_triple(0x80098852u);
        func_8004CCB4(HUD_TEXT, 0x71, 0x30, 0);
    }
}

/* One half of the stacked two-player layout. */
static void hud_stacked_half(s32 player, s32 top, s32 speed_y, s32 place_y, s32 notice_y, f32 map_y) {
    s32 racer = player + 1;
    if (racer_s16(racer, 0x02) == 1) {
        func_80059C2C(player, 0, 0.75f, 0xa0, top + 4);
        return;
    }
    if (racer_s16(racer, 0x50) == 0) {
        u32 vehicle;
        hud_gfx(G_DL, D_80166FF0);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        func_80058614(racer, 0xeb, speed_y);
        func_80058770(racer, 0x118, place_y);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        func_800583B8(racer_s16(racer, RACER_RANK), 0x10e, top);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        lambo_hud_anchor(HUD_ANCHOR_PIN_LEFT);
        func_80058464(racer_s16(racer, RACER_LAP), 0x28, top);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        if (D_800986E0(player) != 0 && racer_s16(racer, 0x02) != 1) {
            D_800986E0(player) -= 1;
            func_80058C48(D_800986D0(player), 0xa0, notice_y, 0.75f);
        }
        vehicle = VEHICLE(BODY_OF(racer));
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_PIN_2P);
        func_80054FFC(48.0f, map_y, U32_AT(vehicle + 0x40), U32_AT(vehicle + 0x44), 0.75f, 0);
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_RESET);
        hud_message(player, 0xa0, top, 0.75f);
    } else {
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        func_800717E0(player);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        hud_triple(0x80098852u + (u32)player * 8u);
        hud_gfx(G_DL, D_80166FF0);
        func_8004D468(HUD_TEXT, 0xdd, top + 0x10, 0);
    }
}

/* One half of the side-by-side two-player layout. */
static void hud_side_half(s32 player) {
    s32 racer = player + 1;
    s32 centre = player ? 0xf0 : 0x50;
    if (racer_s16(racer, 0x02) == 1) {
        func_80059C2C(player, 1, 0.7f, centre, 0x3c);
        return;
    }
    if (racer_s16(racer, 0x50) == 0) {
        hud_speedometer(player, player ? 0xe0 : 0x10, 0xa0, racer);
        func_800583B8(racer_s16(racer, RACER_RANK), player ? 0x118 : 0x28, 0x13);
        if (race_mode != 1) {
            func_80058464(racer_s16(racer, RACER_LAP), player ? 0xc7 : 0x78, 0x13);
        } else {
            hud_gfx(G_DL, D_80166FF0);
            func_80058530(racer_s16(racer, RACER_LAP), player ? 0xb0 : 0x60, 0xdc);
        }
        if (D_800986E0(player) != 0 && racer_s16(racer, 0x02) != 1) {
            D_800986E0(player) -= 1;
            func_80058C48(D_800986D0(player), centre, 0x70, 0.8f);
        }
        hud_message(player, centre, 0x34, 0.8f);
    } else {
        func_800717E0(player);
        hud_triple(0x80098852u + (u32)player * 8u);
        hud_gfx(G_DL, D_80166FF0);
        func_8004D468(HUD_TEXT, player ? 0xd1 : 0x31, 0x3c, 0);
    }
}

static void hud_two_player(void) {
    if (D_800CE7BC == 0) {
        if (race_mode == 1) {
            func_8004CCB4(small_string(0x04), 0x88, 0x70, 1);
            func_8004DB08(D_800CE76E, 3, 1);
            func_8004CCB4(HUD_TEXT, 0xbc, 0x70, 1);
        }
        hud_stacked_half(0, 0x10, 0x68, 0x5e, 0x3e, 84.0f);
        hud_stacked_half(1, 0x80, 0xdc, 0xd2, 0xb6, 204.0f);
        return;
    }
    if (racer_s16(1, 0x02) != 1 || racer_s16(2, 0x02) != 1) {
        hud_blue_strip();
        if (race_mode == 1) {
            func_8004CCB4(small_string(0x04), 0xa0, 0x13, 1);
            func_8004DB08(D_800CE76E, 3, 1);
            func_8004CCB4(HUD_TEXT, 0xa0, 0x22, 1);
        }
        func_80054FFC(160.0f, 190.0f, 0, 0xbf800000u, 1.0f, 1);
    }
    hud_side_half(0);
    hud_side_half(1);
}

/* Quadrant speed readout: the number, then its unit label. The unit flag
 * 0x800CE802 selects the unscaled value or one scaled by a ROM double. */
static void hud_quad_speed(s32 racer, s32 unscaled, u32 scale, enum hud_anchor side,
                           s32 number_x, s32 label_x, s32 y) {
    s32 speed = S32_AT(VEHICLE(BODY_OF(racer)) + VEHICLE_SPEED);
    if (unscaled) func_8004DB08(speed, 3, 0);
    else func_8004DB08((s32)((f64)(f32)speed * F64_AT(scale)), 3, 0);
    lambo_hud_anchor(side);
    func_8004D468(HUD_TEXT, number_x, y, 0);
    func_8004D468(small_string(unscaled ? 0x14 : 0x18), label_x, y, 1);
}

/* Quadrant text for vehicle halfword +0xA8: its digit, or 'N' for zero. */
static void hud_quad_a8_text(s32 racer) {
    s16 value = S16_AT(VEHICLE(BODY_OF(racer)) + 0xa8);
    D_80098830 = value;
    if (value != 0) {
        func_8004DB08(D_80098830, 1, 1);
    } else {
        hud_text(0) = 0x4e;
        hud_text(1) = 0;
    }
}

static void hud_tag(u32 w0, u32 w1, s32 index) {
    hud_gfx(w0, w1);
    hud_gfx(0xb4000000u, ((u32)(index * 0x300) & 0xffffu) << 16);
    hud_gfx(0xb3000000u, 0x04000400u);
}

/* Two textured rectangles per quadrant: one indexed by rank, then one
 * indexed by vehicle halfword +0xA8 when that halfword is nonzero. */
static void hud_quad_tags(s32 racer, u32 first_w0, u32 first_w1, u32 second_w0, u32 second_w1) {
    s16 value;
    D_800986C8 = (s16)(racer_s16(racer, RACER_RANK) - 1);
    hud_tag(first_w0, first_w1, D_800986C8);
    value = S16_AT(VEHICLE(BODY_OF(racer)) + 0xa8);
    D_80098830 = value;
    if (value != 0) {
        s16 clamped = (s16)(D_80098830 - 1);
        D_80098830 = clamped;
        if (clamped >= 4) D_80098830 = 3;
        hud_tag(second_w0, second_w1, D_80098830);
    }
}

static void hud_quad_message(s32 slot, enum hud_anchor side, s32 x, s32 y) {
    s16 message = D_800986B0(slot);
    D_80098830 = message;
    if (message != 0) {
        lambo_hud_anchor(side);
        func_8004D468(string_at(LARGE_STRINGS, D_80098830), x, y, 1);
    }
}

static void hud_quad(void) {
    hud_text(1) = 0;
    hud_text(0) = (s8)(racer_s16(1, RACER_RANK) + 0x30);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_TEXT_BEGIN);
    func_8004CCB4(HUD_TEXT, 0x20, 0x10, 1);
    hud_text(0) = (s8)(racer_s16(2, RACER_RANK) + 0x30);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    func_8004CCB4(HUD_TEXT, 0x110, 0x10, 1);
    hud_text(0) = (s8)(racer_s16(3, RACER_RANK) + 0x30);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    func_8004CCB4(HUD_TEXT, 0x20, 0x80, 1);
    if (player_count == 4) {
        hud_text(0) = (s8)(racer_s16(4, RACER_RANK) + 0x30);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
        func_8004CCB4(HUD_TEXT, 0x110, 0x80, 1);
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    hud_gfx(G_DL, D_80166FF0);
    if (D_800CE802 != 0) {
        hud_quad_speed(1, 0, 0x8008e598u, HUD_ANCHOR_QUAD_LEFT, 0x14, 0x3e, 0x68);
        hud_quad_speed(2, 0, 0x8008e5a0u, HUD_ANCHOR_QUAD_RIGHT, 0xf2, 0x11d, 0x68);
        hud_quad_speed(3, 0, 0x8008e5a8u, HUD_ANCHOR_QUAD_LEFT, 0x14, 0x3e, 0xdc);
        if (player_count == 4) {
            hud_quad_speed(4, 0, 0x8008e5b0u, HUD_ANCHOR_QUAD_RIGHT, 0xf2, 0x11d, 0xdc);
        }
        lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    } else {
        hud_quad_speed(1, 1, 0, HUD_ANCHOR_QUAD_LEFT, 0x14, 0x46, 0x68);
        hud_quad_speed(2, 1, 0, HUD_ANCHOR_QUAD_RIGHT, 0xeb, 0x11d, 0x68);
        hud_quad_speed(3, 1, 0, HUD_ANCHOR_QUAD_LEFT, 0x14, 0x46, 0xdc);
        if (player_count == 4) {
            hud_quad_speed(4, 1, 0, HUD_ANCHOR_QUAD_RIGHT, 0xeb, 0x11d, 0xdc);
        }
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    func_80058530(racer_s16(1, RACER_LAP), 0x60, 0x13);
    func_80058530(racer_s16(2, RACER_LAP), 0xb4, 0x13);
    func_80058530(racer_s16(3, RACER_LAP), 0x60, 0xd8);
    hud_quad_a8_text(1);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    func_8004D468(HUD_TEXT, 0x19, 0x5e, 1);
    hud_quad_a8_text(2);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    func_8004D468(HUD_TEXT, 0x118, 0x5e, 1);
    hud_quad_a8_text(3);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    func_8004D468(HUD_TEXT, 0x19, 0xd2, 1);
    if (player_count == 4) {
        hud_quad_a8_text(4);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
        func_8004D468(HUD_TEXT, 0x118, 0xd2, 1);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
        func_80058530(racer_s16(4, RACER_LAP), 0xb4, 0xd8);
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    hud_gfx(0xe7000000u, 0);
    hud_gfx(0xba000e02u, 0x8000u);
    hud_gfx(0xfd100000u, 0x801651b0u);
    hud_gfx(0xe8000000u, 0);
    hud_gfx(0xf5000100u, 0x07000000u);
    hud_gfx(0xe6000000u, 0);
    hud_gfx(0xf0000000u, 0x0703c000u);
    hud_gfx(0xe7000000u, 0);
    hud_gfx(0xfd500000u, 0x80165028u);
    hud_gfx(0xf5500000u, 0x07050170u);
    hud_gfx(0xe6000000u, 0);
    hud_gfx(0xf3000000u, 0x070bf156u);
    hud_gfx(0xe7000000u, 0);
    hud_gfx(0xf5400c00u, 0x00050170u);
    hud_gfx(0xf2000000u, 0x0017c01cu);
    hud_quad_tags(1, 0xe40ec060u, 0x0009c040u, 0xe40b8194u, 0x00078174u);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    hud_quad_tags(2, 0xe44ac060u, 0x0045c040u, 0xe44b4194u, 0x00474174u);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    hud_quad_tags(3, 0xe40ec220u, 0x0009c200u, 0xe40b8364u, 0x00078344u);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    if (player_count == 4) {
        hud_quad_tags(4, 0xe44ac220u, 0x0045c200u, 0xe44b4364u, 0x00474344u);
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    hud_gfx(G_DL, D_80166FF0);
    hud_quad_message(0, HUD_ANCHOR_QUAD_QUARTER_LEFT, 0x50, 0x20);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    hud_quad_message(1, HUD_ANCHOR_QUAD_QUARTER_RIGHT, 0xf0, 0x20);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    hud_quad_message(2, HUD_ANCHOR_QUAD_QUARTER_LEFT, 0x50, 0x90);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    if (player_count == 4) {
        hud_quad_message(3, HUD_ANCHOR_QUAD_QUARTER_RIGHT, 0xf0, 0x90);
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    if (player_count == 3) {
        lambo_hud_anchor(HUD_ANCHOR_QUAD_PANEL_PIN);
        func_80054FFC(240.0f, 180.0f, 0, 0xbf800000u, 1.0f, 0);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_PANEL_RESET);
    } else {
        func_80054FFC(160.0f, 120.0f, 0, 0xbf800000u, 1.0f, 0);
    }
}

static void hud_message_timers(void) {
    s16 next;
    D_800986D8 = 0;
    do {
        if (D_800986C0(D_800986D8) != 0) D_800986C0(D_800986D8) -= 1;
        else D_800986B0(D_800986D8) = 0;
        if (D_800987E8(D_800986D8) > 0) D_800987E8(D_800986D8) -= D_8008C188;
        else D_800987E8(D_800986D8) = 0;
        next = (s16)(D_800986D8 + 1);
        D_800986D8 = next;
    } while (next < 4);
}

/* Moves the menu cursor 0x800CE810 to the next enabled entry. */
static void hud_menu_cursor(u32 mask, s32 step) {
    s16 cursor;
    if ((pressed_buttons(D_800A39DA) & mask) == 0) return;
    consumed_buttons(D_800A39DA) |= mask;
    pressed_buttons(D_800A39DA) &= ~mask;
    func_80066F84(0x34, 0.5f, 0x5dc0, 0x40, 0);
    do {
        cursor = (s16)(D_800CE810 + step);
        D_800CE810 = cursor;
        if (step < 0) {
            if (cursor < 0) D_800CE810 = 6;
        } else if (cursor == 7) {
            D_800CE810 = 0;
        }
    } while (D_801797D0(D_800CE810) == 0);
}

/* Seven-entry menu drawn while 0x800CE808 is 1. The enabled entries depend
 * on the race mode and player count. */
static void hud_menu(void) {
    s16 enabled;
    s16 next;
    D_800986D8 = 3;
    D_801797D0(6) = 1;
    enabled = D_801797D0(6);
    D_801797D0(3) = enabled;
    D_801797D0(0) = enabled;
    if (race_mode == 3) {
        D_801797D0(2) = 1;
        D_801797D0(1) = D_801797D0(2);
        D_800986D8 += 2;
    } else {
        D_801797D0(1) = 0;
        if (player_count >= 3) {
            D_801797D0(2) = 1;
            D_800986D8 += 1;
        } else {
            D_801797D0(2) = 0;
        }
    }
    if (player_count == 2) {
        D_801797D0(4) = 1;
        D_800986D8 += 1;
    } else {
        D_801797D0(4) = 0;
    }
    D_801797D0(5) = 0;
    hud_menu_cursor(0x800u, -1);
    hud_menu_cursor(0x400u, 1);
    D_80098830 = (s16)(D_800986D8 * 8 + 0xf);
    hud_gfx(0xe7000000u, 0);
    hud_gfx(0xb900031du, 0x0c184240u);
    hud_gfx(0xfcffffffu, 0xfffdf638u);
    hud_gfx(0xfa000000u, 0x18150fc4u);
    hud_gfx((((u32)(D_80098830 + 0x77) & 0x3ffu) << 2) | 0xf6354000u,
        (((u32)(0x78 - D_80098830) & 0x3ffu) << 2) | 0x001a8000u);
    func_8004CCB4(small_string(0x20), 0xa0, 0x7e - D_80098830, 1);
    hud_gfx(G_DL, D_80166FF0);
    D_80098830 = (s16)(0x96 - D_80098830);
    D_800986A0 = 0;
    do {
        if (D_801797D0(D_800986A0) != 0) {
            u32 label = string_at(SMALL_STRINGS, D_80166F48(D_800986A0));
            if (D_800CE810 == D_800986A0) {
                u8 *source = (u8 *)label;
                u8 character;
                s16 at;
                hud_text(0) = 0x40;
                hud_text(1) = 0x20;
                D_800986D8 = 2;
                do {
                    character = *source;
                    hud_text(D_800986D8) = (s8)character;
                    source += 1;
                    D_800986D8 += 1;
                } while (character != 0);
                at = (s16)(D_800986D8 - 1);
                D_800986D8 = at;
                hud_text(at) = 0x20;
                at = (s16)(D_800986D8 + 1);
                D_800986D8 = at;
                hud_text(at) = 0x3d;
                at = (s16)(D_800986D8 + 1);
                D_800986D8 = at;
                hud_text(at) = 0;
                func_8004D468(HUD_TEXT, 0xa0, D_80098830, 1);
            } else {
                func_8004D468(label, 0xa0, D_80098830, 1);
            }
            D_80098830 += 0xf;
        }
        next = (s16)(D_800986A0 + 1);
        D_800986A0 = next;
    } while (next < 7);
}

/* Advances counter 0x800CE7C4 by two per update. Fixed counter values
 * start sounds, consume button bits 0xA000, store vehicle and racer values,
 * and draw one scaled string per 0x32 counts from 0x64. */
static void hud_counter_sequence(void) {
    s16 value;
    D_800CE7C4 += 2;
    if (D_800CE7C4 == 0x14) func_80066F84(0x16, 0.5f, 0x7fff, 0x40, 0);
    if (D_800CE7C4 == 0xfa) {
        func_80066F84(0x1d, 0.94f, 0x5dc0, 0x40, 0);
        D_800CE6B0 = 3;
    }
    if (D_800CE7C4 == 0xf0) {
        D_800986D8 = 1;
        if (player_count > 0) {
            do {
                value = (s16)(pressed_buttons(D_800986D8 - 1) & 0xa000u);
                D_80098830 = value;
                if (value != 0) {
                    pressed_buttons(D_800986D8 - 1) &= ~D_80098830;
                    consumed_buttons(D_800986D8 - 1) |= D_80098830;
                }
                if (S16_AT(VEHICLE(BODY_OF(D_800986D8)) + 0x9e) >= 0xbb9) {
                    S16_AT(VEHICLE(BODY_OF(D_800986D8)) + 0x9e) = 0x514;
                    racer_f32(D_800986D8, 0x38) = 70.0f;
                } else {
                    racer_f32(D_800986D8, 0x38) = 85.0f;
                }
                value = (s16)(D_800986D8 + 1);
                D_800986D8 = value;
            } while (player_count >= value);
        }
    }
    if (D_800CE7C4 >= 0xf1) {
        D_800986D8 = 0;
        if (player_count > 0) {
            do {
                value = (s16)(pressed_buttons(D_800986D8) & 0xa000u);
                D_80098830 = value;
                if (value != 0 || race_mode == 4) {
                    pressed_buttons(D_800986D8) &= ~D_80098830;
                    consumed_buttons(D_800986D8) |= D_80098830;
                    S16_AT(VEHICLE(BODY_OF(D_800986D8)) + 0x9e) = 0xdac;
                    racer_f32(D_800986D8 + 1, 0x38) = 105.0f;
                }
                value = (s16)(D_800986D8 + 1);
                D_800986D8 = value;
            } while (value < player_count);
        }
    }
    value = D_800CE7C4;
    if (value == 0x64 || value == 0x96 || value == 0xc8) {
        func_80066F84(0, 0.8f, 0x5dc0, 0x40, 0);
    }
    D_80098830 = D_800CE7C4;
    value = (s16)(D_80098830 - 0x64);
    D_80098830 = value;
    if (value > 0) {
        D_800986D8 = 0;
        while (D_80098830 >= 0x32) {
            D_80098830 -= 0x32;
            D_800986D8 += 1;
        }
        value = (s16)(D_80098830 - 0x14);
        D_80098830 = value;
        if (value < 0) {
            D_800CE790 = 1.0f;
            D_80098830 = 0xff;
        } else {
            D_800CE790 = (f32)((f64)(f32)D_80098830 * F64_AT(0x8008e5b8u) + 1.0);
            D_80098830 = (s16)(0xf0 - D_80098830 * 0x10);
        }
        if (D_80098830 > 0) {
            func_8004C070(string_at(0x8013e6e8u, D_800986D8), 0xa0, 0x6e, D_800CE790, D_80098830);
        }
    }
}

__attribute__((section(".recomp_patch")))
void func_80050860(void) {
    lambo_hud_anchor(HUD_ANCHOR_SPLIT_WIDE_END);
    hud_gfx(G_DL, 0x8011efd8u);
    hud_gfx(0x01030040u, 0x000a2c40u);
    if (race_mode == 4) {
        if (D_800A3A10 == 0) {
            hud_gfx(G_DL, D_80166FF0);
            func_8004D468(small_string(0x8c), 0xa0, 0xbe, 1);
            func_8004D468(small_string(0x90), 0xa0, 0xc8, 1);
        } else if (D_800CE7C4 >= 0x123 && (game_tick & 0x40) != 0 && D_800A2D08 == 0xff) {
            func_8004C070(large_string(0x4c), 0xa0, 0x1e, 1.0f, 0xdc);
        }
    } else {
        s16 players = player_count;
        if (players == 1) hud_one_player();
        else if (players == 2) hud_two_player();
        else if (players == 3 || players == 4) hud_quad();
        lambo_hud_anchor(HUD_ANCHOR_QUAD_TEXT_END);
        if (D_800CE808 == 0) hud_message_timers();
        if (D_800CE808 == 1) hud_menu();
    }
    if (D_800CE6B0 >= 2 && D_800CE808 == 0 && D_800CE7C4 < 0x12a) hud_counter_sequence();
}
