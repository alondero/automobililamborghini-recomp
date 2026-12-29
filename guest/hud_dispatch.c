#include "hud_dispatch.h"
#include "hud_decimal.h"
#include "tire_display.h"

/* Recovered USA per-frame 2D dispatcher, runtime 0x8004FC60..0x80053A4C
 * (ROM 0x50860..0x5464C). It runs on the game thread after the 3D scene has
 * been emitted. It selects a layout from the race mode and player count,
 * calls the 2D emitters in their original order, appends display-list
 * commands through the shared cursor, advances the message timers, runs the
 * in-race menu, and advances the opening counter. Helper emitters stay outgoing
 * calls. Port presentation enters only through lambo_hud_anchor(), the
 * blue-strip query, the expanded-field rank text below and the optional tire
 * display in guest/tire_display.c; see docs/hud-dispatch-source.md. */

#define BLUE_STRIP_DL 0x80167170u

static void hud_gfx(u32 w0, u32 w1) {
    u32 *command = (u32 *)display_list_cursor;
    display_list_cursor = (u32)(command + 2);
    command[0] = w0;
    command[1] = w1;
}

static void hud_time(const RaceTime *time) {
    write_time_text(time->field[1], time->field[2], time->field[3]);
}

/* The decorative strip keeps its command slot so neighbouring commands do
 * not move; the host setting turns the call into a no-op command. */
static void hud_blue_strip(void) {
    u32 *command = (u32 *)display_list_cursor;
    display_list_cursor = (u32)(command + 2);
    command[0] = RUN_LIST;
    command[1] = BLUE_STRIP_DL;
    if (lambo_hud_blue_bar_removed()) {
        command[0] = 0;
        command[1] = 0;
    }
}

static void hud_place_text(s32 place) {
    hud_decimal((s8 *)&hud_text(0), place);
}

/* Two-digit places need room: the port moves the number left and its
 * ordinal suffix right by 20 pixels. */
static s32 hud_place_is_wide(void) {
    return racers[1].place >= 10;
}

static void hud_place_suffix_position(void) {
    s16 suffix = (s16)(racers[1].place - 1);
    scratch = suffix;
    if (suffix >= 4) scratch = 3;
    if (scratch != 0) second_index = 0x90;
    else second_index = 0x86;
    if (hud_place_is_wide()) second_index += 20;
}

static void hud_speedometer(s32 player, s32 x, s32 y, s32 body_slot) {
    const Vehicle *vehicle;
    scratch_vehicle = vehicle_of_channel[body_slot];
    row = (s16)vehicles[scratch_vehicle].category;
    vehicle = &vehicles[scratch_vehicle];
    draw_rev_counter(player, x, y, (f32)vehicle->speed, (f32)vehicle->engine_speed,
        (f32)engines[row].shift_speed, vehicle->gear);
}

static void hud_message(s32 slot, s32 x, s32 y, f32 scale) {
    s16 message = notice[slot + 1];
    scratch = message;
    if (message != 0) draw_large_text(string_at(LARGE_STRINGS, scratch), x, y, scale, 0xff);
}

/* One-player sequence shown while racer 1 field +0x02 is 1. Step
 * 0x80098718 selects a scaled string, then the place with its suffix, then
 * the settled place with two formatted time rows. */
static void hud_place_sequence(void) {
    s16 step = banner_phase[0];
    if (step == 0) {
        banner_clock[0] += 1;
        if (banner_clock[0] >= 0x1e) {
            banner_phase[0] += 1;
            banner_clock[0] = 0;
        }
        work = (f32)((f64)(f32)banner_clock[0] * F64_AT(0x8008e560u) + 0.5);
        if (F64_AT(0x8008e568u) < (f64)work) {
            scratch = (s16)(s32)(F64_AT(0x8008e580u) -
                ((f64)work - F64_AT(0x8008e570u)) * F64_AT(0x8008e578u));
        } else {
            scratch = 0xff;
        }
        if (racers[1].place == 1) {
            draw_large_text(large_string(0x18), 0xa0, 0x3c, work, scratch);
        } else {
            draw_large_text(large_string(0x20), 0xa0, 0x3c, work, scratch);
        }
    } else if (step == 1) {
        s16 place;
        banner_clock[0] += 2;
        if (banner_clock[0] >= 0x14) banner_phase[0] += 1;
        work = (f32)(3.0 - (f64)(f32)banner_clock[0] * F64_AT(0x8008e588u));
        if (2.25 < (f64)work) {
            scratch = (s16)(s32)(F64_AT(0x8008e590u) - ((f64)work - 2.25) * 256.0);
        } else {
            scratch = 0xff;
        }
        place = racers[now_channel].place;
        hud_text(0) = (s8)(place + 0x30);
        hud_text(1) = 0;
        hud_place_text(place);
        draw_large_text(HUD_TEXT, hud_place_is_wide() ? 0x50 : 0x64, 0x3c, work, scratch);
        hud_place_suffix_position();
        draw_large_text(string_at(0x8013e70cu, scratch), second_index,
            0x28 - (0x14 - banner_clock[0]) * 4, 1.0f, 0xff);
        draw_large_text(large_string(0x60), (0x14 - banner_clock[0]) * 8 + 0xd2, 0x50, 1.0f, 0xff);
    } else if (step == 2) {
        s16 place = racers[1].place;
        hud_text(0) = (s8)(place + 0x30);
        hud_text(1) = 0;
        hud_place_text(place);
        draw_large_text(HUD_TEXT, hud_place_is_wide() ? 0x50 : 0x64, 0x3c, 2.0f, 0xff);
        hud_place_suffix_position();
        draw_large_text(string_at(0x8013e70cu, scratch), second_index, 0x32, 1.0f, 0xff);
        draw_large_text(large_string(0x60), 0xd2, 0x46, 1.0f, 0xff);
        hud_gfx(RUN_LIST, LIST_SMALL_FONT);
        hud_time(&race_times[now_channel - 1]);
        draw_small_text(small_string(0x58), 0x74, 0xbe, 1);
        draw_small_text(HUD_TEXT, 0xcc, 0xbe, 1);
        hud_time(&own_best[now_channel - 1]);
        draw_small_text(small_string(0x84), 0x74, 0xd2, 1);
        draw_small_text(HUD_TEXT, 0xc4, 0xd2, 1);
    }
}

/* Time-trial top row: previous laps on the left, record and best lap on
 * the right. */
static void hud_time_trial_row(void) {
    s16 lap;
    hud_gfx(RUN_LIST, LIST_SMALL_FONT);
    lambo_hud_anchor(HUD_ANCHOR_PIN_LEFT);
    draw_small_text(small_string(0x64), 0x3c, 0x14, 1);
    lap = racers[now_channel].lap;
    third_index = lap;
    if (lap >= 2) {
        s16 next;
        counter = 1;
        do {
            scratch = (s16)(counter * 10 + 0x15);
            hud_text(0) = 0x2d;
            hud_text(1) = (s8)(counter + 0x30);
            hud_text(2) = 0x3a;
            hud_text(3) = 0;
            draw_small_text(HUD_TEXT, 0x1a, scratch, 1);
            hud_time(lap_time(0, third_index - 2));
            draw_small_text(HUD_TEXT, 0x46, scratch, 1);
            next = (s16)(third_index - 1);
            third_index = next;
            if (next < 2) break;
            next = (s16)(counter + 1);
            counter = next;
        } while (next < 5);
    } else {
        hud_text(0) = 0x2d;
        hud_text(1) = 0x31;
        hud_text(2) = 0x3a;
        hud_text(3) = 0;
        draw_small_text(HUD_TEXT, 0x1a, 0x1f, 1);
        write_time_text(0x3c, 0, 0);
        draw_small_text(HUD_TEXT, 0x46, 0x1f, 1);
    }
    lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
    draw_small_text(small_string(0x68), 0x104, 0x14, 1);
    hud_time(&best_lap);
    draw_small_text(HUD_TEXT, 0x104, 0x1f, 1);
    draw_small_text(small_string(0x10), 0x104, 0x30, 1);
    hud_time(&own_best[0]);
    draw_small_text(HUD_TEXT, 0x104, 0x3b, 1);
}

static void hud_one_player(void) {
    if (racers[1].status == RACER_FINISHED) {
        hud_place_sequence();
        return;
    }
    hud_blue_strip();
    if (racers[1].pit_view == 0) {
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        hud_speedometer(0, 0xdc, 0x98, 1);
    }
    lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    if (race_mode != MODE_TIME_TRIAL) {
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        draw_place_readout(racers[1].rank, 0x118, 0x13);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        lambo_hud_anchor(HUD_ANCHOR_PIN_LEFT);
        draw_chrome_lap_counter(racers[1].lap, 0x28, 0x13);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    } else {
        hud_time_trial_row();
    }
    lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
    if (race_mode != MODE_ARCADE) {
        hud_gfx(RUN_LIST, LIST_SMALL_FONT);
        draw_small_text(small_string(0x08), 0xa0, 0x14, 1);
        hud_time(&lap_clock[0]);
        draw_small_text(HUD_TEXT, 0x81, 0x1f, 0);
        if (notice_blocked[0] != 0 && race_mode != MODE_TIME_TRIAL) {
            hud_time(&last_lap[0]);
            draw_small_text(small_string(0x0c), 0x30, 0x48, 1);
            draw_small_text(HUD_TEXT, 0x30, 0x52, 1);
            hud_time(&own_best[0]);
            draw_small_text(small_string(0x10), 0x110, 0x48, 1);
            draw_small_text(HUD_TEXT, 0x110, 0x52, 1);
        }
    } else {
        draw_chrome_text(small_string(0x04), 0xa0, 0x13, 1);
        write_number(arcade_time, 3, 1);
        draw_chrome_text(HUD_TEXT, 0xa0, 0x22, 1);
    }
    hud_message(0, 0xa0, 0x32, 1.0f);
    if (racers[1].status != RACER_FINISHED) {
        if (turn_sign_ticks[1] != 0) {
            turn_sign_ticks[1] -= 1;
            draw_curve_arrow(turn_sign[1], 0xa0, 0x70, 1.0f);
        }
        if (pit_sign_ticks[1] != 0 && pit_stops_enabled != 0) {
            pit_sign_ticks[1] -= 1;
            draw_pit_lane_sign(pit_sign[1], 0xa0, 0x70, 0x70, F32_AT(0x8008e558u));
        }
    }
    if (racers[1].pit_view == 0) {
        const Vehicle *const vehicle = &vehicles[vehicle_of_channel[1]];
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_PIN);
        draw_minimap(56.0f, 188.0f, vehicle->facing_x, vehicle->facing_z, 1.0f, 1);
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_RESET);
    } else {
        draw_pit_gauges(0);
        hud_time(&pit_clocks[0]);
        draw_chrome_text(HUD_TEXT, 0x71, 0x30, 0);
    }
}

/* One half of the stacked two-player layout. */
static void hud_stacked_half(s32 player, s32 top, s32 speed_y, s32 place_y, s32 notice_y, f32 map_y) {
    s32 racer = player + 1;
    if (racers[racer].status == RACER_FINISHED) {
        draw_finish_banner(player, 0, 0.75f, 0xa0, top + 4);
        return;
    }
    if (racers[racer].pit_view == 0) {
        const Vehicle *vehicle;
        hud_gfx(RUN_LIST, LIST_SMALL_FONT);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        draw_speed_readout(racer, 0xeb, speed_y);
        draw_gear_readout(racer, 0x118, place_y);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        draw_place_readout(racers[racer].rank, 0x10e, top);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        lambo_hud_anchor(HUD_ANCHOR_PIN_LEFT);
        draw_chrome_lap_counter(racers[racer].lap, 0x28, top);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        if (turn_sign_ticks[player + 1] != 0 && racers[racer].status != RACER_FINISHED) {
            turn_sign_ticks[player + 1] -= 1;
            draw_curve_arrow(turn_sign[player + 1], 0xa0, notice_y, 0.75f);
        }
        vehicle = &vehicles[vehicle_of_channel[racer]];
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_PIN_2P);
        draw_minimap(48.0f, map_y, vehicle->facing_x, vehicle->facing_z, 0.75f, 0);
        lambo_hud_anchor(HUD_ANCHOR_MINIMAP_RESET);
        hud_message(player, 0xa0, top, 0.75f);
    } else {
        lambo_hud_anchor(HUD_ANCHOR_PIN_RIGHT);
        draw_pit_gauges(player);
        lambo_hud_anchor(HUD_ANCHOR_PIN_RESET);
        hud_time(&pit_clocks[player]);
        hud_gfx(RUN_LIST, LIST_SMALL_FONT);
        draw_small_text(HUD_TEXT, 0xdd, top + 0x10, 0);
    }
}

/* One half of the side-by-side two-player layout. */
static void hud_side_half(s32 player) {
    s32 racer = player + 1;
    s32 centre = player ? 0xf0 : 0x50;
    if (racers[racer].status == RACER_FINISHED) {
        draw_finish_banner(player, 1, 0.7f, centre, 0x3c);
        return;
    }
    if (racers[racer].pit_view == 0) {
        hud_speedometer(player, player ? 0xe0 : 0x10, 0xa0, racer);
        draw_place_readout(racers[racer].rank, player ? 0x118 : 0x28, 0x13);
        if (race_mode != MODE_ARCADE) {
            draw_chrome_lap_counter(racers[racer].lap, player ? 0xc7 : 0x78, 0x13);
        } else {
            hud_gfx(RUN_LIST, LIST_SMALL_FONT);
            draw_small_lap_counter(racers[racer].lap, player ? 0xb0 : 0x60, 0xdc);
        }
        if (turn_sign_ticks[player + 1] != 0 && racers[racer].status != RACER_FINISHED) {
            turn_sign_ticks[player + 1] -= 1;
            draw_curve_arrow(turn_sign[player + 1], centre, 0x70, 0.8f);
        }
        hud_message(player, centre, 0x34, 0.8f);
    } else {
        draw_pit_gauges(player);
        hud_time(&pit_clocks[player]);
        hud_gfx(RUN_LIST, LIST_SMALL_FONT);
        draw_small_text(HUD_TEXT, player ? 0xd1 : 0x31, 0x3c, 0);
    }
}

static void hud_two_player(void) {
    if (split_layout == 0) {
        if (race_mode == MODE_ARCADE) {
            draw_chrome_text(small_string(0x04), 0x88, 0x70, 1);
            write_number(arcade_time, 3, 1);
            draw_chrome_text(HUD_TEXT, 0xbc, 0x70, 1);
        }
        hud_stacked_half(0, 0x10, 0x68, 0x5e, 0x3e, 84.0f);
        hud_stacked_half(1, 0x80, 0xdc, 0xd2, 0xb6, 204.0f);
        return;
    }
    if (racers[1].status != RACER_FINISHED || racers[2].status != RACER_FINISHED) {
        hud_blue_strip();
        if (race_mode == MODE_ARCADE) {
            draw_chrome_text(small_string(0x04), 0xa0, 0x13, 1);
            write_number(arcade_time, 3, 1);
            draw_chrome_text(HUD_TEXT, 0xa0, 0x22, 1);
        }
        draw_minimap(160.0f, 190.0f, 0.0f, -1.0f, 1.0f, 1);
    }
    hud_side_half(0);
    hud_side_half(1);
}

/* Quadrant speed readout: the number, then its unit label. The unit flag
 * 0x800CE802 selects the unscaled value or one scaled by a ROM double. */
static void hud_quad_speed(s32 racer, s32 unscaled, u32 scale, enum hud_anchor side,
                           s32 number_x, s32 label_x, s32 y) {
    s32 speed = vehicles[vehicle_of_channel[racer]].speed;
    if (unscaled) write_number(speed, 3, 0);
    else write_number((s32)((f64)(f32)speed * F64_AT(scale)), 3, 0);
    lambo_hud_anchor(side);
    draw_small_text(HUD_TEXT, number_x, y, 0);
    draw_small_text(small_string(unscaled ? 0x14 : 0x18), label_x, y, 1);
}

/* Quadrant text for vehicle halfword +0xA8: its digit, or 'N' for zero. */
static void hud_quad_a8_text(s32 racer) {
    s16 value = vehicles[vehicle_of_channel[racer]].gear;
    scratch = value;
    if (value != 0) {
        write_number(scratch, 1, 1);
    } else {
        hud_text(0) = 0x4e;
        hud_text(1) = 0;
    }
}

static void hud_tag(u32 w0, u32 w1, s32 index) {
    hud_gfx(w0, w1);
    hud_gfx(RECTANGLE_TEXEL, ((u32)(index * 0x300) & 0xffffu) << 16);
    hud_gfx(RECTANGLE_STEP, ONE_TEXEL_PER_PIXEL);
}

/* Two textured rectangles per quadrant: one indexed by rank, then one
 * indexed by vehicle halfword +0xA8 when that halfword is nonzero. */
static void hud_quad_tags(s32 racer, u32 first_w0, u32 first_w1, u32 second_w0, u32 second_w1) {
    s16 value;
    viewport_port = (s16)(racers[racer].rank - 1);
    hud_tag(first_w0, first_w1, viewport_port);
    value = vehicles[vehicle_of_channel[racer]].gear;
    scratch = value;
    if (value != 0) {
        s16 clamped = (s16)(scratch - 1);
        scratch = clamped;
        if (clamped >= 4) scratch = 3;
        hud_tag(second_w0, second_w1, scratch);
    }
}

static void hud_quad_message(s32 slot, enum hud_anchor side, s32 x, s32 y) {
    s16 message = notice[slot + 1];
    scratch = message;
    if (message != 0) {
        lambo_hud_anchor(side);
        draw_small_text(string_at(LARGE_STRINGS, scratch), x, y, 1);
    }
}

static void hud_quad(void) {
    hud_text(1) = 0;
    hud_text(0) = (s8)(racers[1].rank + 0x30);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_TEXT_BEGIN);
    draw_chrome_text(HUD_TEXT, 0x20, 0x10, 1);
    hud_text(0) = (s8)(racers[2].rank + 0x30);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    draw_chrome_text(HUD_TEXT, 0x110, 0x10, 1);
    hud_text(0) = (s8)(racers[3].rank + 0x30);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    draw_chrome_text(HUD_TEXT, 0x20, 0x80, 1);
    if (player_count == 4) {
        hud_text(0) = (s8)(racers[4].rank + 0x30);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
        draw_chrome_text(HUD_TEXT, 0x110, 0x80, 1);
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    hud_gfx(RUN_LIST, LIST_SMALL_FONT);
    if (show_mph != 0) {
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
    draw_small_lap_counter(racers[1].lap, 0x60, 0x13);
    draw_small_lap_counter(racers[2].lap, 0xb4, 0x13);
    draw_small_lap_counter(racers[3].lap, 0x60, 0xd8);
    hud_quad_a8_text(1);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    draw_small_text(HUD_TEXT, 0x19, 0x5e, 1);
    hud_quad_a8_text(2);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    draw_small_text(HUD_TEXT, 0x118, 0x5e, 1);
    hud_quad_a8_text(3);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    draw_small_text(HUD_TEXT, 0x19, 0xd2, 1);
    if (player_count == 4) {
        hud_quad_a8_text(4);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
        draw_small_text(HUD_TEXT, 0x118, 0xd2, 1);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
        draw_small_lap_counter(racers[4].lap, 0xb4, 0xd8);
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    hud_gfx(PIPE_SYNC, 0);
    hud_gfx(SET_PALETTE_MODE, PALETTE_COLORS);
    hud_gfx(SET_PICTURE | PIXELS_COLOR_16, GEAR_GATE_PALETTE);
    hud_gfx(TILE_SYNC, 0);
    hud_gfx(SET_TILE | TILE_PALETTES, 0x07000000u);
    hud_gfx(LOAD_SYNC, 0);
    hud_gfx(LOAD_PALETTE, 0x0703c000u);
    hud_gfx(PIPE_SYNC, 0);
    hud_gfx(SET_PICTURE | PIXELS_PALETTE_16, GEAR_GATE);
    hud_gfx(SET_TILE | PIXELS_PALETTE_16, 0x07050170u);
    hud_gfx(LOAD_SYNC, 0);
    hud_gfx(LOAD_BLOCK, 0x070bf156u);
    hud_gfx(PIPE_SYNC, 0);
    hud_gfx(SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(6), 0x00050170u);
    hud_gfx(SET_TILE_SIZE, 0x0017c01cu);
    hud_quad_tags(1, TEXTURED_RECTANGLE | 0x0ec060, 0x0009c040u, TEXTURED_RECTANGLE | 0x0b8194, 0x00078174u);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    hud_quad_tags(2, TEXTURED_RECTANGLE | 0x4ac060, 0x0045c040u, TEXTURED_RECTANGLE | 0x4b4194, 0x00474174u);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_LEFT);
    hud_quad_tags(3, TEXTURED_RECTANGLE | 0x0ec220, 0x0009c200u, TEXTURED_RECTANGLE | 0x0b8364, 0x00078344u);
    lambo_hud_anchor(HUD_ANCHOR_QUAD_RIGHT);
    if (player_count == 4) {
        hud_quad_tags(4, TEXTURED_RECTANGLE | 0x4ac220, 0x0045c200u, TEXTURED_RECTANGLE | 0x4b4364, 0x00474344u);
    }
    lambo_hud_anchor(HUD_ANCHOR_QUAD_NONE);
    hud_gfx(RUN_LIST, LIST_SMALL_FONT);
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
        draw_minimap(240.0f, 180.0f, 0.0f, -1.0f, 1.0f, 0);
        lambo_hud_anchor(HUD_ANCHOR_QUAD_PANEL_RESET);
    } else {
        draw_minimap(160.0f, 120.0f, 0.0f, -1.0f, 1.0f, 0);
    }
}

static void hud_message_timers(void) {
    s16 next;
    counter = 0;
    do {
        if (notice_ticks[counter + 1] != 0) notice_ticks[counter + 1] -= 1;
        else notice[counter + 1] = 0;
        if (notice_blocked[counter] > 0) notice_blocked[counter] -= last_frame_retraces;
        else notice_blocked[counter] = 0;
        next = (s16)(counter + 1);
        counter = next;
    } while (next < 4);
}

/* Moves the menu cursor 0x800CE810 to the next enabled entry. */
static void hud_menu_cursor(u32 mask, s32 step) {
    s16 cursor;
    if ((pressed_buttons(menu_port) & mask) == 0) return;
    consumed_buttons(menu_port) |= mask;
    pressed_buttons(menu_port) &= ~mask;
    play_sound(0x34, 0.5f, 0x5dc0, 0x40, 0);
    do {
        cursor = (s16)((s16)pause_cursor + step);
        pause_cursor = cursor;
        if (step < 0) {
            if (cursor < 0) pause_cursor = 6;
        } else if (cursor == 7) {
            pause_cursor = 0;
        }
    } while (D_801797D0((s16)pause_cursor) == 0);
}

/* Seven-entry menu drawn while 0x800CE808 is 1. The enabled entries depend
 * on the race mode and player count. */
static void hud_menu(void) {
    s16 enabled;
    s16 next;
    counter = 3;
    D_801797D0(6) = 1;
    enabled = D_801797D0(6);
    D_801797D0(3) = enabled;
    D_801797D0(0) = enabled;
    if (race_mode == MODE_CHAMPIONSHIP) {
        D_801797D0(2) = 1;
        D_801797D0(1) = D_801797D0(2);
        counter += 2;
    } else {
        D_801797D0(1) = 0;
        if (player_count >= 3) {
            D_801797D0(2) = 1;
            counter += 1;
        } else {
            D_801797D0(2) = 0;
        }
    }
    if (player_count == 2) {
        D_801797D0(4) = 1;
        counter += 1;
    } else {
        D_801797D0(4) = 0;
    }
    D_801797D0(5) = 0;
    hud_menu_cursor(0x800u, -1);
    hud_menu_cursor(0x400u, 1);
    scratch = (s16)(counter * 8 + 0xf);
    hud_gfx(PIPE_SYNC, 0);
    hud_gfx(SET_RENDER_MODE, 0x0c184240u);
    hud_gfx(SET_COMBINE | 0xffffff, 0xfffdf638u);
    hud_gfx(SET_PRIMITIVE_COLOR, 0x18150fc4u);
    hud_gfx((((u32)(scratch + 0x77) & 0x3ffu) << 2) | FILL_RECTANGLE | 0x354000,
        (((u32)(0x78 - scratch) & 0x3ffu) << 2) | 0x001a8000u);
    draw_chrome_text(small_string(0x20), 0xa0, 0x7e - scratch, 1);
    hud_gfx(RUN_LIST, LIST_SMALL_FONT);
    scratch = (s16)(0x96 - scratch);
    part_index = 0;
    do {
        if (D_801797D0(part_index) != 0) {
            u32 label = string_at(SMALL_STRINGS, D_80166F48(part_index));
            if ((s16)pause_cursor == part_index) {
                u8 *source = (u8 *)label;
                u8 character;
                s16 at;
                hud_text(0) = 0x40;
                hud_text(1) = 0x20;
                counter = 2;
                do {
                    character = *source;
                    hud_text(counter) = (s8)character;
                    source += 1;
                    counter += 1;
                } while (character != 0);
                at = (s16)(counter - 1);
                counter = at;
                hud_text(at) = 0x20;
                at = (s16)(counter + 1);
                counter = at;
                hud_text(at) = 0x3d;
                at = (s16)(counter + 1);
                counter = at;
                hud_text(at) = 0;
                draw_small_text(HUD_TEXT, 0xa0, scratch, 1);
            } else {
                draw_small_text(label, 0xa0, scratch, 1);
            }
            scratch += 0xf;
        }
        next = (s16)(part_index + 1);
        part_index = next;
    } while (next < 7);
}

/* Advances counter 0x800CE7C4 by two per update. Fixed counter values
 * start sounds, consume button bits 0xA000, store vehicle and racer values,
 * and draw one scaled string per 0x32 counts from 0x64. */
static void hud_counter_sequence(void) {
    s16 value;
    D_800CE7C4 += 2;
    if (D_800CE7C4 == 0x14) play_sound(0x16, 0.5f, 0x7fff, 0x40, 0);
    if (D_800CE7C4 == 0xfa) {
        play_sound(0x1d, 0.94f, 0x5dc0, 0x40, 0);
        race_phase = PHASE_RACING;
    }
    if (D_800CE7C4 == 0xf0) {
        counter = 1;
        if (player_count > 0) {
            do {
                value = (s16)(pressed_buttons(counter - 1) & BUTTONS_THROTTLE);
                scratch = value;
                if (value != 0) {
                    pressed_buttons(counter - 1) &= ~scratch;
                    consumed_buttons(counter - 1) |= scratch;
                }
                if (vehicles[vehicle_of_channel[counter]].engine_speed >= 0xbb9) {
                    vehicles[vehicle_of_channel[counter]].engine_speed = 0x514;
                    racers[counter].pace = 70.0f;
                } else {
                    racers[counter].pace = 85.0f;
                }
                value = (s16)(counter + 1);
                counter = value;
            } while (player_count >= value);
        }
    }
    if (D_800CE7C4 >= 0xf1) {
        counter = 0;
        if (player_count > 0) {
            do {
                value = (s16)(pressed_buttons(counter) & BUTTONS_THROTTLE);
                scratch = value;
                if (value != 0 || race_mode == MODE_DEMO) {
                    pressed_buttons(counter) &= ~scratch;
                    consumed_buttons(counter) |= scratch;
                    vehicles[vehicle_of_channel[counter]].engine_speed = 0xdac;
                    racers[counter + 1].pace = 105.0f;
                }
                value = (s16)(counter + 1);
                counter = value;
            } while (value < player_count);
        }
    }
    value = D_800CE7C4;
    if (value == 0x64 || value == 0x96 || value == 0xc8) {
        play_sound(0, 0.8f, 0x5dc0, 0x40, 0);
    }
    scratch = D_800CE7C4;
    value = (s16)(scratch - 0x64);
    scratch = value;
    if (value > 0) {
        counter = 0;
        while (scratch >= 0x32) {
            scratch -= 0x32;
            counter += 1;
        }
        value = (s16)(scratch - 0x14);
        scratch = value;
        if (value < 0) {
            work = 1.0f;
            scratch = 0xff;
        } else {
            work = (f32)((f64)(f32)scratch * F64_AT(0x8008e5b8u) + 1.0);
            scratch = (s16)(0xf0 - scratch * 0x10);
        }
        if (scratch > 0) {
            draw_large_text(string_at(0x8013e6e8u, counter), 0xa0, 0x6e, work, scratch);
        }
    }
}

__attribute__((section(".recomp_patch")))
void draw_race_hud(void) {
    lambo_hud_anchor(HUD_ANCHOR_SPLIT_WIDE_END);
    hud_gfx(RUN_LIST, LIST_VIEW_FULL);
    hud_gfx(LOAD_PROJECTION, rsp_address(SCREEN_MATRIX));
    if (race_mode == MODE_DEMO) {
        if (control_scheme(0) == 0) {
            hud_gfx(RUN_LIST, LIST_SMALL_FONT);
            draw_small_text(small_string(0x8c), 0xa0, 0xbe, 1);
            draw_small_text(small_string(0x90), 0xa0, 0xc8, 1);
        } else if (D_800CE7C4 >= 0x123 && (game_tick & 0x40) != 0 && fade_level == FADE_CLEAR) {
            draw_large_text(large_string(0x4c), 0xa0, 0x1e, 1.0f, 0xdc);
        }
    } else {
        s16 players = player_count;
        if (players == 1) hud_one_player();
        else if (players == 2) hud_two_player();
        else if (players == 3 || players == 4) hud_quad();
        lambo_hud_anchor(HUD_ANCHOR_QUAD_TEXT_END);
        if (pause_menu == 0) hud_message_timers();
        draw_tire_display();
        if (pause_menu == 1) hud_menu();
    }
    if (race_phase >= PHASE_COUNTDOWN && pause_menu == 0 && D_800CE7C4 < 0x12a) hud_counter_sequence();
}
