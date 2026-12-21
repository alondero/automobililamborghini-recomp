#include "game_flow.h"

/* Recovered USA race frame state machine, runtime 0x800024F8..0x80005418
 * (ROM 0x30F8..0x6018). The top-level dispatcher calls it once per frame in
 * game states 7 and 8, on the game thread. One call opens a graphics task,
 * advances the race, runs the pause menu and the race phase, and then builds
 * the complete frame in producer order: projections, environment, one scene
 * per viewport, lens flare, 2D layer. The original keeps loop counters and
 * working values in fixed globals that other code reads, so every store is
 * preserved. Port behavior enters only through the lambo_flow_* calls.
 * Evidence, layouts and seam contracts: docs/game-flow-source.md. */

#define G_DL 0x06000000u
#define G_MTX_PROJECTION_LOAD 0x01030040u
#define G_MTX_PROJECTION_MULTIPLY 0x01010040u

/* The cursor moves before the command words are evaluated, as in the
 * original statement order. */
#define GFX(word0, word1) do { \
        u32 *command_ = (u32 *)display_list_cursor; \
        display_list_cursor = (u32)(command_ + 2); \
        command_[0] = (u32)(word0); \
        command_[1] = (u32)(word1); \
    } while (0)

/* The original compiler's float-to-unsigned sequence: truncate toward zero,
 * use the upper half-range from 2^31, and yield all ones for a negative word
 * or a value that cannot be represented. */
static u32 unsigned_word(f32 value) {
    s32 word;
    if ((value != value) || !(value < 4294967296.0f) || (value < -2147483648.0f)) return 0xffffffffu;
    if (value < 2147483648.0f) {
        word = (s32)value;
        return word < 0 ? 0xffffffffu : (u32)word;
    }
    return (u32)(s32)(value - 2147483648.0f) | 0x80000000u;
}

static void begin_transition(void) {
    D_800A2D04 = -0x10;
    D_800A2D06 = 0;
    D_800A2D08 = 0xff;
}

static void load_race(s32 state) {
    func_800676B4();
    func_80008ECC();
    game_state = (s16)state;
}

/* Move the confirm and START bits of D_80098830 from pressed to consumed. */
static void consume_buttons(void) {
    consumed_buttons(menu_port) |= D_80098830;
    pressed_buttons(menu_port) &= ~D_80098830;
}

static void begin_task(void) {
    task_matrices = TASK_SLOTS + (u32)(task_index * TASK_STRIDE) + 0x68;
    display_list_cursor = task_matrices + 0x1c0;
    lambo_flow_seam(FLOW_SEAM_TASK_BEGIN);
    matrix_count = (s16)(task_index << 9);
    D_800BB078 = 0;
    D_800A2D0A = 1;
    light_count = (s16)(task_index << 5);
}

static void update_rumble(void) {
    for (D_800986D8 = 0; D_800986D8 < 4; ++D_800986D8) {
        if (rumble_ticks(D_800986D8) > 0 && rumble_intensity(D_800986D8) != 0 && race_mode != 4) {
            rumble_ticks(D_800986D8) -= 1;
            func_8006A8B4(D_800986D8, rumble_intensity(D_800986D8));
        } else {
            rumble_intensity(D_800986D8) = 0;
            rumble_ticks(D_800986D8) = rumble_intensity(D_800986D8);
            func_8006A8B4(D_800986D8, 5);
        }
    }
}

/* Engine note of the nearest other car, panned around the player's camera.
 * nearest_sound is negative while the note may not restart, zero when it must
 * start, and positive while it is held. */
static void update_nearest_engine(void) {
    if (player_count < 2 && nearest_distance < NEAREST_AUDIBLE && nearest_racer > 0) {
        D_800CE7A0 = (f32)((f64)(NEAREST_RANGE - nearest_distance) * PITCH_SCALE_A * PITCH_SCALE_B);
        D_8009869C = BODY_OF(nearest_racer);
        delta_x = vehicle_f32(D_8009869C, 0x14) - camera_x(1);
        delta_z = vehicle_f32(D_8009869C, 0x1c) - camera_z(1);
        scratch_distance = func_80075720(delta_x * delta_x + delta_z * delta_z);
        if (scratch_distance != 0.0f) {
            D_800CE7C0 = (delta_z * camera_forward_x(1) - camera_forward_z(1) * delta_x) / scratch_distance;
        } else {
            D_800CE7C0 = 0.0f;
        }
        D_80098830 = (s16)(racer_s16(nearest_racer, 0x28) << 7);
        if (nearest_sound < 0) {
            nearest_sound += 1;
            return;
        }
        if (nearest_sound == 0) {
            func_80066F84(0x3f, racer_f32(nearest_racer, 0x60), (s32)D_800CE7A0,
                          (s32)unsigned_word(64.0f * D_800CE7C0 + 64.0f), D_80098830);
        } else {
            func_800671F8(0x3f, 7, racer_f32(nearest_racer, 0x60), (s32)D_800CE7A0,
                          (s32)unsigned_word(64.0f * D_800CE7C0 + 64.0f));
            func_80067328(0x3f, D_80098830);
        }
        nearest_sound = 8;
    } else if (nearest_sound > 0) {
        nearest_sound -= 1;
        if (nearest_sound == 0) {
            func_800673A0(0x3f);
            nearest_sound = -8;
        }
    }
}

static void update_race(void) {
    if (pause_menu != 0 || race_phase == 1) {
        func_8002807C();
        return;
    }
    nearest_distance = NEAREST_RESET;
    nearest_racer = -1;
    func_80019D20(scene_root_near);
    func_80019D20(scene_root_far);
    update_rumble();
    update_nearest_engine();
    func_800657CC();
    func_80031960();
    func_80009158();
}

/* Rank the field by repeated selection: +0x0A counts laps, worth 100 each,
 * and +0x1C is progress within the lap. A picked racer's progress becomes -1
 * so the next pass skips it. */
static void rank_racers(void) {
    for (D_800986F8 = 1; D_800986F8 <= field_size; ++D_800986F8) {
        scratch_distance = 0.0f;
        for (D_800986D8 = 1; D_800986D8 <= field_size; ++D_800986D8) {
            if (racer_s16(D_800986D8, 0x00) != 1) continue;
            D_800CE798 = racer_f32(D_800986D8, 0x1c);
            if (!(0.0f <= D_800CE798)) continue;
            D_800CE798 += (f32)(racer_s16(D_800986D8, 0x0a) * 100);
            if (scratch_distance < D_800CE798) {
                scratch_distance = D_800CE798;
                D_800986E8 = D_800986D8;
            }
        }
        racer_s16(D_800986E8, RACER_RANK) = D_800986F8;
        racer_f32(D_800986E8, 0x1c) = -1.0f;
        if (D_800986F8 == 1) D_80098736 = D_800986E8;
    }
}

static void open_pause_menu(void) {
    for (D_800986D8 = 0; D_800986D8 < player_count; ++D_800986D8) {
        if (pressed_buttons(D_800986D8) & BUTTON_START) {
            menu_port = D_800986D8;
            break;
        }
    }
    D_80098830 = (s16)(pressed_buttons(menu_port) & BUTTONS_CONFIRM);
    consume_buttons();
    pause_menu = 1;
    pause_cursor = 0;
    menu_repeat(menu_port) = 1;
    for (D_800986D8 = 0; D_800986D8 < 4; ++D_800986D8) {
        rumble_intensity(D_800986D8) = 0;
        rumble_ticks(D_800986D8) = rumble_intensity(D_800986D8);
        func_8006A8B4(D_800986D8, 5);
    }
    for (D_800986D8 = 0; D_800986D8 < 4; ++D_800986D8) {
        D_80098830 = (s16)(D_800986D8 + 0x3e);
        if (func_80067428(D_80098830) != 0) {
            func_800671F8(D_80098830, 2, -1.0f, 0x1388, 0xff);
        }
    }
}

static void run_unpaused(void) {
    D_80098830 = 0;
    for (D_800986D8 = 0; D_800986D8 < player_count; ++D_800986D8) {
        D_80098830 |= pressed_buttons(D_800986D8);
    }
    if (!(D_80098830 & BUTTON_START)) return;
    if (race_mode == 4 || race_phase == 1) {
        if (D_800A2D08 == 0xff) func_80008E90();
    } else if (race_phase == 4 || race_phase == 5) {
        if (D_800A2D04 == 0) begin_transition();
    } else {
        open_pause_menu();
    }
}

/* Give the next place to a computer car whose halfword at `field` holds the
 * wanted order. Leaves D_800986D8 past the field when there is none. */
static void place_computer_car(s32 field) {
    for (D_800986D8 = 1; D_800986D8 <= field_size; ++D_800986D8) {
        if (vehicle_s16(BODY_OF(D_800986D8), VEHICLE_CHANNEL) >= FIRST_AI_CHANNEL &&
            racer_s16(D_800986D8, field) == D_800986F8) {
            racer_s16(D_800986D8, RACER_RANK) = D_800986E8;
            racer_s16(D_800986D8, RACER_PLACE) = racer_s16(D_800986D8, RACER_RANK);
            D_800986F8 += 1;
            D_800986E8 += 1;
            return;
        }
    }
}

/* Quitting from the pause menu: computer cars take the front places in their
 * finishing or current order, then the players follow with cleared results. */
static void retire_players(void) {
    D_800986F8 = 1;
    D_800986E8 = 1;
    while (field_size - player_count >= D_800986E8) {
        place_computer_car(RACER_PLACE);
        if (field_size < D_800986D8) {
            place_computer_car(RACER_RANK);
            if (field_size < D_800986D8) D_800986F8 += 1;
        }
    }
    for (D_800986F8 = 1; D_800986F8 <= field_size; ++D_800986F8) {
        for (D_800986D8 = 1; D_800986D8 <= field_size; ++D_800986D8) {
            if (vehicle_s16(BODY_OF(D_800986D8), VEHICLE_CHANNEL) < FIRST_AI_CHANNEL &&
                racer_s16(D_800986D8, RACER_RANK) == D_800986F8) {
                u32 result = RESULT(D_800986D8, race_round);
                racer_s16(D_800986D8, RACER_PLACE) = D_800986E8;
                D_800986E8 += 1;
                S16_AT(result + 6) = -1;
                S16_AT(result + 4) = -1;
                S16_AT(result + 2) = -1;
                break;
            }
        }
    }
}

static void run_pause_menu(void) {
    func_800256C0();
    D_80098830 = (s16)(pressed_buttons(menu_port) & BUTTONS_CONFIRM);
    if (D_80098830 == 0) return;
    consume_buttons();
    func_80066F84(0x37, 0.5f, 0x4002, 0x40, 0);
    switch (pause_cursor) {
    case 0: /* continue */
        pause_menu = 0;
        menu_repeat(menu_port) = 0;
        break;
    case 1: /* restart */
        race_round -= 1;
        func_800676B4();
        func_80008ECC();
        lambo_flow_seam(FLOW_SEAM_RACE_RESTART);
        game_state = 7;
        break;
    case 2: /* retire */
        if (player_count < 3) {
            retire_players();
            load_race(9);
        } else {
            load_race(0xf);
        }
        break;
    case 3: /* view adjustment */
        pause_menu = 2;
        menu_repeat(menu_port) = 0;
        break;
    case 4: /* two-player split direction */
        split_layout ^= 1;
        break;
    case 6: /* leave the race */
        race_phase = 1;
        pause_menu = 0;
        begin_transition();
        break;
    default:
        break;
    }
}

static void reset_views(void) {
    for (D_800986D8 = 1; D_800986D8 <= player_count; ++D_800986D8) {
        if (racer_s16(D_800986D8, RACER_PIT_VIEW) == 0) {
            camera_heading(D_800986D8) = 0;
            D_80098830 = player_count == 2 && split_layout == 1 ? 5 : player_count;
            camera_distance(D_800986D8) = default_distance(camera_view(D_800986D8), D_80098830);
        } else {
            camera_heading(D_800986D8) = 0x3c;
            camera_distance(D_800986D8) = player_count < 2 ? 0x384 : 0x4b0;
        }
    }
}

/* Dead zone of -3..3, then a symmetric limit. */
static void load_stick(u32 sample, s32 limit) {
    D_80098830 = S8_AT(sample);
    if (D_80098830 < 4 && D_80098830 >= -3) {
        D_80098830 = 0;
        return;
    }
    if (D_80098830 > limit) D_80098830 = (s16)limit;
    if (D_80098830 < -limit) D_80098830 = (s16)-limit;
}

static void run_view_adjustment(void) {
    D_80098830 = (s16)(pressed_buttons(menu_port) & BUTTONS_CONFIRM);
    if (D_80098830 != 0) {
        consume_buttons();
        pause_menu = 1;
        menu_repeat(menu_port) = 1;
        reset_views();
    }
    for (D_800986D8 = 0; D_800986D8 < player_count; ++D_800986D8) {
        u32 pad = pad_records + (u32)(D_800986D8 * 6);
        D_800986F8 = (s16)(D_800986D8 + 1);
        load_stick(pad + 3, 0x3c);
        camera_distance_raw(D_800986F8) -= D_80098830;
        if (camera_distance_raw(D_800986F8) < 0xc9) camera_distance_raw(D_800986F8) = 0xc8;
        if (camera_distance_raw(D_800986F8) >= 0xdad) camera_distance_raw(D_800986F8) = 0xdac;
        load_stick(pad + 2, 0x40);
        D_80098830 >>= 3;
        camera_heading(D_800986F8) -= D_80098830;
        if (camera_heading(D_800986F8) >= 0x168) camera_heading(D_800986F8) -= 0x168;
    }
}

static void run_pause_state(void) {
    switch (pause_menu) {
    case 0:
        run_unpaused();
        break;
    case 1:
        run_pause_menu();
        break;
    case 2:
        run_view_adjustment();
        break;
    case 3:
        /* The original then clears both halfwords again for one player, but
         * it has just stored a player count of zero. */
        player_count = 0;
        D_8009B1AC = D_8009B19C;
        D_8009B19C = 0;
        break;
    default:
        break;
    }
}

static void advance_round(void) {
    for (D_800986D8 = 1; D_800986D8 <= field_size; ++D_800986D8) {
        if (racer_s16(D_800986D8, RACER_PLACE) < 0) {
            racer_s16(D_800986D8, RACER_PLACE) = racer_s16(D_800986D8, RACER_RANK);
        }
    }
    switch (race_mode) {
    case 1:
        race_round += 1;
        if (race_round >= 3) {
            load_race(0xb);
        } else {
            race_circuit += 1;
            load_race(7);
        }
        break;
    case 2:
        func_80008ECC();
        game_state = 9;
        break;
    case 3:
        if (D_800CE6B6 >= race_round) {
            func_80008ECC();
            game_state = 9;
        } else {
            func_80008E90();
        }
        break;
    default:
        break;
    }
}

static void run_race_phase(void) {
    switch (race_phase) {
    case 1:
        if (D_800A2D08 == 0) func_80008E90();
        break;
    case 3:
        if (race_mode != 4) break;
        if (D_800A2D04 == 0) {
            demo_timer -= 1;
            if (demo_timer < 0) begin_transition();
        }
        if (D_800A2D08 == 0) func_80008E90();
        break;
    case 4:
        if (phase_timer == 0 || D_800A2D08 == 0) {
            func_80008E90();
        } else {
            phase_timer -= 1;
            if (phase_timer == 0x21) begin_transition();
        }
        break;
    case 5:
        phase_timer -= 1;
        if (phase_timer == 0 && (player_count >= 3 || race_mode == 1)) begin_transition();
        if (D_800A2D08 == 0) advance_round();
        break;
    default:
        break;
    }
}

static void projection(u32 matrix, f32 fov, f32 aspect, f32 far, f32 scale) {
    func_80075500(matrix, (u32)&perspective_scale, lambo_flow_fov(fov), aspect, 1.0f, far, scale);
}

static void build_projections(void) {
    switch ((u16)player_count) {
    case 0:
    case 1:
        projection(task_matrices, 40.0f, 1.33333337f, FAR_PLANE_FULL, 20.0f);
        break;
    case 2:
        for (D_800986D8 = 0; D_800986D8 < 2; ++D_800986D8) {
            u32 matrix = task_matrices + (u32)(D_800986D8 << 6);
            if (split_layout != 0) {
                projection(matrix, 52.0f, 0.711111128f, 450.0f, 10.0f);
            } else if (racer_s16(D_800986D8 + 1, RACER_PIT_VIEW) == 0) {
                projection(matrix, 20.0f, 2.66666675f, 450.0f, 20.0f);
            } else {
                projection(matrix, 20.0f, 1.66666663f, 450.0f, 20.0f);
            }
        }
        break;
    case 3:
    case 4:
        projection(task_matrices, 32.0f, 1.33333337f, FAR_PLANE_QUAD, 15.0f);
        break;
    default:
        break;
    }
}

/* One environment variant's light record. */
static u32 variant_light(void) {
    return U32_AT(track_header + (u32)(environment_variant * 0x1c) + 0x1d4);
}

static void emit_environment(void) {
    GFX(0xbc000006u, 0);
    GFX(0xbc000406u, PHYSICAL(D_800A39C8));
    GFX(0xbc000806u, PHYSICAL(U32_AT(D_800C6C20 + (u32)(task_index * TASK_STRIDE))));
    GFX(0xbc000c06u, PHYSICAL(D_80344800));
    GFX(0xbc00000eu, perspective_scale);
    lambo_flow_seam(FLOW_SEAM_SPLIT_WIDE_BEGIN);
    GFX(G_DL, DL_VIEW_FULL);
    GFX(G_DL, DL_8011EF98);
    if (player_count >= 3) {
        GFX(0xf7000000u, ((u32)fog_red << 24) | ((u32)fog_green << 16) | ((u32)fog_blue << 8) | 0xff);
        GFX(G_DL, DL_8011F100);
    }
    if (player_count == 2) {
        if (racer_s16(1, RACER_PIT_VIEW) != 0) GFX(G_DL, DL_8011F130);
        if (racer_s16(2, RACER_PIT_VIEW) != 0) GFX(G_DL, DL_8011F178);
    }
    GFX(G_DL, DL_8011F208);
    GFX(G_DL, DL_8011F2A0);
    {
        u32 *command = (u32 *)display_list_cursor;
        s32 range;
        display_list_cursor = (u32)(command + 2);
        command[0] = 0xbc000008u;
        range = fog_far - fog_near;
        /* The original stops on its divide guard; so does this build. */
        if (range == 0) __builtin_trap();
        command[1] = ((u32)(0x1f400 / range) << 16) |
                     ((u32)((0x1f400 - fog_near * 0x100) / range) & 0xffff);
    }
    GFX(0xf8000000u, ((u32)fog_red << 24) | ((u32)fog_green << 16) | ((u32)fog_blue << 8) | 0xff);
    cached_light_scale = 1.0f;
    if (player_count < 3) {
        environment_variant = 0;
        GFX(0xbc000002u, 0x80000060u);
        GFX(0x03860010u, variant_light() + 8);
        GFX(0x03880010u, variant_light() + 0x18);
        GFX(0x038a0010u, variant_light());
    } else {
        environment_variant = 2;
        GFX(0xbc000002u, 0x80000040u);
        GFX(0x03860010u, variant_light() + 8);
        GFX(0x03880010u, variant_light());
    }
}

static void emit_viewport(void) {
    switch ((u16)player_count) {
    case 0:
    case 1:
        GFX(G_DL, DL_VIEW_FULL);
        break;
    case 2:
        if (split_layout != 0) {
            GFX(G_DL, viewport == 1 ? DL_VIEW_LEFT : DL_VIEW_RIGHT);
        } else if (racer_s16(viewport, RACER_PIT_VIEW) == 0) {
            GFX(G_DL, viewport == 1 ? DL_VIEW_TOP : DL_VIEW_BOTTOM);
        } else {
            GFX(G_DL, viewport == 1 ? DL_VIEW_TOP_PIT : DL_VIEW_BOTTOM_PIT);
        }
        break;
    case 3:
    case 4:
        GFX(G_DL, U32_AT(QUAD_VIEWS + (u32)(viewport * 4)));
        break;
    default:
        break;
    }
}

/* The view matrix of this frame's viewport, then the world geometry list. */
static void emit_view_matrix(void) {
    GFX(G_MTX_PROJECTION_MULTIPLY, PHYSICAL(task_matrices + (u32)(D_800A2DBE << 6) + 0xc0));
    GFX(G_DL, DL_8011F2A0);
}

/* A viewport in the pit view looks at its own pit box: record 1 or 2, or 1 or
 * 0 facing the other way on a reversed circuit. */
static void draw_pit_view(void) {
    u32 place;
    if (race_reversed == 0) {
        D_8009869C = viewport;
        scratch_angle = F32_AT(PIT_PLACE(race_circuit, D_8009869C) + 0xc);
    } else {
        D_8009869C = (s16)(2 - viewport);
        scratch_angle = (f32)((f64)F32_AT(PIT_PLACE(race_circuit, D_8009869C) + 0xc) + HALF_TURN);
    }
    D_800CE7C0 = func_80075730(scratch_angle);
    D_800CE7C8 = func_800758F0(scratch_angle);
    place = PIT_PLACE(race_circuit, D_8009869C);
    func_80071148(F32_AT(place), F32_AT(place + 4), F32_AT(place + 8), D_800CE7C0, D_800CE7C8, viewport - 1);
}

static void draw_player_view(void) {
    viewport_body = BODY_OF(viewport);
    current_channel = viewport;
    func_80032450();
    emit_viewport();
    GFX(G_DL, DL_8011EF98);
    lambo_flow_seam(FLOW_SEAM_SKY_BEGIN);
    if (player_count != 2) {
        GFX(G_MTX_PROJECTION_LOAD, PHYSICAL(task_matrices));
    } else {
        GFX(G_MTX_PROJECTION_LOAD, PHYSICAL(task_matrices + (u32)(viewport << 6) - 0x40));
    }
    if (lambo_flow_sky_visible(player_count < 3)) func_800102D8();
    lambo_flow_seam(FLOW_SEAM_SKY_END);
    emit_view_matrix();
    func_8000A6C0(scene_root_near);
    if (racer_s16(viewport, RACER_PIT_VIEW) != 0) {
        draw_pit_view();
    } else if (player_count < 3) {
        func_800165FC();
    }
    func_8000A6C0(scene_root_far);
    if (player_count < 3) {
        func_8000F068(0);
        func_8000F068(viewport);
    }
    lambo_flow_seam(FLOW_SEAM_CAMERA_OVERLAY);
}

static void draw_views(void) {
    D_800A2DBE = 0;
    for (viewport = 1; viewport <= player_count; ++viewport) {
        draw_player_view();
        D_800A2DBE += 1;
    }
    if (player_count == 3) {
        GFX(G_DL, DL_VIEW_FULL);
        GFX(G_DL, DL_8011EF98);
        lambo_flow_seam(FLOW_SEAM_PANEL_BEGIN);
        GFX(G_DL, DL_8011F1C0);
    }
    lambo_flow_seam(FLOW_SEAM_PANEL_END);
}

/* With no players one full-screen view uses racer 1's body. */
static void draw_spectator_view(void) {
    D_800A2DBE = 0;
    current_channel = 1;
    viewport = 1;
    viewport_body = BODY_OF(viewport);
    func_80032450();
    GFX(G_DL, DL_VIEW_FULL);
    GFX(G_DL, DL_8011EF98);
    lambo_flow_seam(FLOW_SEAM_SKY_BEGIN);
    GFX(G_MTX_PROJECTION_LOAD, PHYSICAL(task_matrices));
    func_800102D8();
    lambo_flow_seam(FLOW_SEAM_SKY_END);
    emit_view_matrix();
    func_8000A6C0(scene_root_near);
    func_800165FC();
    func_8000A6C0(scene_root_far);
    func_8000F068(0);
    func_8000F068(viewport);
}

__attribute__((section(".recomp_patch")))
void func_800030F8(void) {
    begin_task();
    update_race();
    func_800152BC();
    if (race_phase == 3 && pause_menu == 0) rank_racers();
    run_pause_state();
    run_race_phase();
    build_projections();
    emit_environment();
    drawn_count = 0;
    if (player_count != 0) draw_views();
    else draw_spectator_view();
    if (player_count < 2 && race_circuit != 4) func_80036854();
    lambo_flow_seam(FLOW_SEAM_CAMERA_OVERLAY);
    func_80050860();
}
