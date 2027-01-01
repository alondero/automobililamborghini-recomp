#include "game_flow.h"
#include "mirror_view.h"
#include "ghost_car.h"
#include "native_ticks.h"

/* Recovered USA race frame state machine, runtime 0x800024F8..0x80005418
 * (ROM 0x30F8..0x6018). The top-level dispatcher calls it once per frame in
 * game states 7 and 8, on the game thread. One call opens a graphics task,
 * advances the race, runs the pause menu and the race phase, and then builds
 * the complete frame in producer order: projections, environment, one scene
 * per viewport, lens flare, 2D layer. The original keeps loop counters and
 * working values in fixed globals that other code reads, so every store is
 * preserved. Port behavior enters only through the lambo_flow_* calls.
 * Evidence, layouts and seam contracts: docs/game-flow-source.md. */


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
    fade_step = -0x10;
    fade_delay = 0;
    fade_level = 0xff;
}

static void load_race(s32 state) {
    stop_music();
    stop_race_effects();
    game_state = (s16)state;
}

/* Move the confirm and START bits of scratch from pressed to consumed. */
static void consume_buttons(void) {
    consumed_buttons(menu_port) |= scratch;
    pressed_buttons(menu_port) &= ~scratch;
}

static void begin_task(void) {
    task_matrices = (u32)this_slot->matrices;
    display_list_cursor = task_matrices + sizeof this_slot->matrices;
    lambo_flow_seam(FLOW_SEAM_TASK_BEGIN);
    matrix_index = (s16)(task_index << 9);
    skid_vertex_count = 0;
    cloth_waves = 1;
    light_count = (s16)(task_index << 5);
}

static void update_rumble(void) {
    for (counter = 0; counter < 4; ++counter) {
        if (rumble_ticks(counter) > 0 && rumble_intensity(counter) != 0 && race_mode != MODE_DEMO) {
            rumble_ticks(counter) -= 1;
            request_rumble(counter, rumble_intensity(counter));
        } else {
            rumble_intensity(counter) = 0;
            rumble_ticks(counter) = rumble_intensity(counter);
            request_rumble(counter, 5);
        }
    }
}

/* Engine note of the nearest other car, panned around the player's camera.
 * nearest_sound is negative while the note may not restart, zero when it must
 * start, and positive while it is held. */
static void update_nearest_engine(void) {
    if (player_count < 2 && nearest_distance < NEAREST_AUDIBLE && nearest_racer > 0) {
        reach = (f32)((f64)(NEAREST_RANGE - nearest_distance) * PITCH_SCALE_A * PITCH_SCALE_B);
        scratch_vehicle = vehicle_of_channel[nearest_racer];
        delta_x = vehicles[scratch_vehicle].position_x - camera_x[1];
        delta_z = vehicles[scratch_vehicle].position_z - camera_z[1];
        scratch_distance = square_root(delta_x * delta_x + delta_z * delta_z);
        if (scratch_distance != 0.0f) {
            sine = (delta_z * camera_forward_x[1] - camera_forward_z[1] * delta_x) / scratch_distance;
        } else {
            sine = 0.0f;
        }
        scratch = (s16)(racers[nearest_racer].in_tunnel << 7);
        if (nearest_sound < 0) {
            nearest_sound += 1;
            return;
        }
        if (nearest_sound == 0) {
            play_sound(0x3f, racers[nearest_racer].engine_pitch, (s32)reach,
                          (s32)unsigned_word(64.0f * sine + 64.0f), scratch);
        } else {
            change_sound(0x3f, 7, racers[nearest_racer].engine_pitch, (s32)reach,
                          (s32)unsigned_word(64.0f * sine + 64.0f));
            set_sound_echo(0x3f, scratch);
        }
        nearest_sound = 8;
    } else if (nearest_sound > 0) {
        nearest_sound -= 1;
        if (nearest_sound == 0) {
            stop_sound(0x3f);
            nearest_sound = -8;
        }
    }
}

static void start_vehicles(void) {
    nearest_distance = NEAREST_RESET;
    nearest_racer = -1;
    update_vehicles(static_tail);
    update_vehicles(moving_tail);
}

static void update_race(void) {
    if (pause_menu != 0 || race_phase == PHASE_LEAVING) {
        update_car_shadows();
        return;
    }
    start_vehicles();
    update_rumble();
    update_nearest_engine();
    resolve_car_contacts();
    update_puff_lists();
    update_pace_control();
}

/* Rank the field by repeated selection: +0x0A counts laps, worth 100 each,
 * and +0x1C is progress within the lap. A picked racer's progress becomes -1
 * so the next pass skips it. */
static void rank_racers(void) {
    for (second_index = 1; second_index <= field_size; ++second_index) {
        scratch_distance = 0.0f;
        for (counter = 1; counter <= field_size; ++counter) {
            if (racers[counter].active != 1) continue;
            work_b = racers[counter].lap_percent;
            if (!(0.0f <= work_b)) continue;
            work_b += (f32)(racers[counter].checkpoint_lap * 100);
            if (scratch_distance < work_b) {
                scratch_distance = work_b;
                row = counter;
            }
        }
        racers[row].rank = second_index;
        racers[row].lap_percent = -1.0f;
        if (second_index == 1) leader_channel = row;
    }
}

static void open_pause_menu(void) {
    for (counter = 0; counter < player_count; ++counter) {
        if (pressed_buttons(counter) & BUTTON_START) {
            menu_port = counter;
            break;
        }
    }
    scratch = (s16)(pressed_buttons(menu_port) & BUTTONS_CONFIRM);
    consume_buttons();
    pause_menu = PAUSE_MENU;
    pause_cursor = 0;
    menu_repeat(menu_port) = 1;
    for (counter = 0; counter < 4; ++counter) {
        rumble_intensity(counter) = 0;
        rumble_ticks(counter) = rumble_intensity(counter);
        request_rumble(counter, 5);
    }
    for (counter = 0; counter < 4; ++counter) {
        scratch = (s16)(counter + 0x3e);
        if (sound_in_use(scratch) != 0) {
            change_sound(scratch, 2, -1.0f, 0x1388, 0xff);
        }
    }
}

static void run_unpaused(void) {
    scratch = 0;
    for (counter = 0; counter < player_count; ++counter) {
        scratch |= pressed_buttons(counter);
    }
    if (!(scratch & BUTTON_START)) return;
    if (race_mode == MODE_DEMO || race_phase == PHASE_LEAVING) {
        if (fade_level == FADE_CLEAR) stop_effects_and_leave_race();
    } else if (race_phase == PHASE_TIME_OUT || race_phase == PHASE_FINISHED) {
        if (fade_step == 0) begin_transition();
    } else {
        open_pause_menu();
    }
}

/* Give the next place to the computer car that holds the wanted order, by its
 * frozen place or by its live rank. Leaves counter past the field when there is none. */
static void place_computer_car(s32 by_place) {
    for (counter = 1; counter <= field_size; ++counter) {
        if (vehicles[vehicle_of_channel[counter]].channel >= FIRST_COMPUTER_CHANNEL &&
            (by_place ? racers[counter].place : racers[counter].rank) == second_index) {
            racers[counter].rank = row;
            racers[counter].place = racers[counter].rank;
            second_index += 1;
            row += 1;
            return;
        }
    }
}

/* Quitting from the pause menu: computer cars take the front places in their
 * finishing or current order, then the players follow with cleared results. */
static void retire_players(void) {
    second_index = 1;
    row = 1;
    while (field_size - player_count >= row) {
        place_computer_car(1);
        if (field_size < counter) {
            place_computer_car(0);
            if (field_size < counter) second_index += 1;
        }
    }
    for (second_index = 1; second_index <= field_size; ++second_index) {
        for (counter = 1; counter <= field_size; ++counter) {
            if (vehicles[vehicle_of_channel[counter]].channel < FIRST_COMPUTER_CHANNEL &&
                racers[counter].rank == second_index) {
                RaceTime *const result = round_time(counter - 1, race_round);
                racers[counter].place = row;
                row += 1;
                result->part[TICKS] = -1;
                result->part[SECONDS] = -1;
                result->part[MINUTES] = -1;
                break;
            }
        }
    }
}

/* The same race again. The original offers it in a championship only, whose
 * setup counts the round again. */
__attribute__((noinline)) void restart_race(void) {
    if (race_mode == MODE_CHAMPIONSHIP || !lambo_quick_restart()) race_round -= 1;
    stop_music();
    stop_race_effects();
    lambo_flow_seam(FLOW_SEAM_RACE_RESTART);
    game_state = STATE_RACE;
}

static void run_pause_menu(void) {
    reset_player_tire_sounds();
    scratch = (s16)(pressed_buttons(menu_port) & BUTTONS_CONFIRM);
    if (scratch == 0) return;
    consume_buttons();
    play_sound(0x37, 0.5f, 0x4002, CENTER_PAN, 0);
    switch (pause_cursor) {
    case 0: /* continue */
        pause_menu = PAUSE_OFF;
        menu_repeat(menu_port) = 0;
        break;
    case 1: /* restart */
        restart_race();
        break;
    case 2: /* retire */
        if (player_count < 3) {
            retire_players();
            load_race(STATE_RACE_RESULTS);
        } else {
            load_race(STATE_SPLIT_RESULTS);
        }
        break;
    case 3: /* view adjustment */
        pause_menu = PAUSE_VIEW;
        menu_repeat(menu_port) = 0;
        break;
    case 4: /* two-player split direction */
        split_layout ^= 1;
        break;
    case 5: /* the port's replay */
        lambo_watch(WATCH_REPLAY);  /* starts with the next frame */
        break;
    case 7: /* the port's photo mode */
        lambo_watch(WATCH_PHOTO);
        break;
    case 6: /* leave the race */
        race_phase = PHASE_LEAVING;
        pause_menu = PAUSE_OFF;
        begin_transition();
        break;
    default:
        break;
    }
}

static void reset_views(void) {
    for (counter = 1; counter <= player_count; ++counter) {
        if (racers[counter].pit_view == 0) {
            camera_heading[counter] = 0;
            scratch = player_count == 2 && split_layout == 1 ? 5 : player_count;
            camera_distance[counter] = default_distance(camera_view[counter], scratch);
        } else {
            camera_heading[counter] = 0x3c;
            camera_distance[counter] = player_count < 2 ? 0x384 : 0x4b0;
        }
    }
}

/* Dead zone of -3..3, then a symmetric limit. */
static void load_stick(const s8 *sample, s32 limit) {
    scratch = *sample;
    if (scratch < 4 && scratch >= -3) {
        scratch = 0;
        return;
    }
    if (scratch > limit) scratch = (s16)limit;
    if (scratch < -limit) scratch = (s16)-limit;
}

static void run_view_adjustment(void) {
    scratch = (s16)(pressed_buttons(menu_port) & BUTTONS_CONFIRM);
    if (scratch != 0) {
        consume_buttons();
        pause_menu = PAUSE_MENU;
        menu_repeat(menu_port) = 1;
        reset_views();
    }
    for (counter = 0; counter < player_count; ++counter) {
        const Pad *const pad = &selected_pad[counter];
        second_index = (s16)(counter + 1);
        load_stick(&pad->stick_y, 0x3c);
        camera_distance[second_index] -= scratch;
        if (camera_distance[second_index] < 0xc9) camera_distance[second_index] = 0xc8;
        if (camera_distance[second_index] >= 0xdad) camera_distance[second_index] = 0xdac;
        load_stick(&pad->stick_x, 0x40);
        scratch >>= 3;
        camera_heading[second_index] -= scratch;
        if (camera_heading[second_index] >= 0x168) camera_heading[second_index] -= 0x168;
    }
}

static void run_pause_state(void) {
    switch (pause_menu) {
    case PAUSE_OFF:
        run_unpaused();
        break;
    case PAUSE_MENU:
        run_pause_menu();
        break;
    case PAUSE_VIEW:
        run_view_adjustment();
        break;
    case 3:
        /* The original then clears both halfwords again for one player, but
         * it has just stored a player count of zero. */
        player_count = 0;
        unused_8009b1ac = unused_8009b19c;
        unused_8009b19c = 0;
        break;
    default:
        break;
    }
}

static void advance_round(void) {
    for (counter = 1; counter <= field_size; ++counter) {
        if (racers[counter].place < 0) {
            racers[counter].place = racers[counter].rank;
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
        stop_race_effects();
        game_state = STATE_RACE_RESULTS;
        break;
    case 3:
        if (championship_rounds >= race_round) {
            stop_race_effects();
            game_state = STATE_RACE_RESULTS;
        } else {
            stop_effects_and_leave_race();
        }
        break;
    default:
        break;
    }
}

static void run_race_phase(void) {
    switch (race_phase) {
    case 1:
        if (fade_level == 0) stop_effects_and_leave_race();
        break;
    case 3:
        if (race_mode != MODE_DEMO) break;
        if (fade_step == 0) {
            demo_timer -= 1;
            if (demo_timer < 0) begin_transition();
        }
        if (fade_level == 0) stop_effects_and_leave_race();
        break;
    case 4:
        if (phase_timer == 0 || fade_level == 0) {
            stop_effects_and_leave_race();
        } else {
            phase_timer -= 1;
            if (phase_timer == 0x21) begin_transition();
        }
        break;
    case 5:
        phase_timer -= 1;
        if (phase_timer == 0 && (player_count >= 3 || race_mode == MODE_ARCADE)) begin_transition();
        if (fade_level == 0) advance_round();
        break;
    default:
        break;
    }
}

static void projection(s32 view, u32 matrix, f32 fov, f32 aspect, f32 far, f32 scale) {
    make_perspective_matrix(matrix, (u32)&perspective_scale, lambo_flow_view_fov(fov, view), aspect, 1.0f, far, scale);
}

static void build_projections(void) {
    switch ((u16)player_count) {
    case 0:
    case 1:
        projection(1, task_matrices, 40.0f, 1.33333337f, FAR_PLANE_FULL, 20.0f);
        break;
    case 2:
        for (counter = 0; counter < 2; ++counter) {
            u32 matrix = task_matrices + (u32)(counter << 6);
            if (split_layout != 0) {
                projection(counter + 1, matrix, 52.0f, 0.711111128f, 450.0f, 10.0f);
            } else if (racers[counter + 1].pit_view == 0) {
                projection(counter + 1, matrix, 20.0f, 2.66666675f, 450.0f, 20.0f);
            } else {
                projection(counter + 1, matrix, 20.0f, 1.66666663f, 450.0f, 20.0f);
            }
        }
        break;
    case 3:
    case 4:
        projection(0, task_matrices, 32.0f, 1.33333337f, FAR_PLANE_QUAD, 15.0f);
        break;
    default:
        break;
    }
}

/* Fog is computed in 256ths: 500 of them make the whole range of depth. */
#define FOG_ONE 0x1f400

static const SceneLights *variant_light(void) {
    return (const SceneLights *)track_header->environments[cached_light].lights;
}

static void emit_environment(void) {
    GFX(SET_SEGMENT(SEGMENT_NONE), 0);
    GFX(SET_SEGMENT(SEGMENT_ASSETS), rsp_address(asset_segment));
    GFX(SET_SEGMENT(SEGMENT_PICTURE), rsp_address(this_slot->picture));
    GFX(SET_SEGMENT(SEGMENT_DEPTH), rsp_address(DEPTH_BUFFER));
    GFX(SET_PERSPECTIVE_SCALE, perspective_scale);
    lambo_flow_seam(FLOW_SEAM_SPLIT_WIDE_BEGIN);
    GFX(RUN_LIST, LIST_VIEW_FULL);
    GFX(RUN_LIST, LIST_PLAIN_MODES);
    if (player_count >= 3) {
        GFX(SET_FILL_COLOR, ((u32)fog_red << 24) | ((u32)fog_green << 16) | ((u32)fog_blue << 8) | 0xff);
        GFX(RUN_LIST, LIST_FILL_SCREEN);
    }
    if (player_count == 2) {
        if (racers[1].pit_view != 0) GFX(RUN_LIST, LIST_BLACKEN_TOP);
        if (racers[2].pit_view != 0) GFX(RUN_LIST, LIST_BLACKEN_BOTTOM);
    }
    GFX(RUN_LIST, LIST_CLEAR_DEPTH);
    GFX(RUN_LIST, LIST_SCENE_MODES);
    {
        u32 *command = (u32 *)display_list_cursor;
        s32 range;
        display_list_cursor = (u32)(command + 2);
        command[0] = SET_FOG_RANGE;
        range = fog_far - fog_near;
        /* The original stops on its divide guard; so does this build. */
        if (range == 0) __builtin_trap();
        command[1] = ((u32)(FOG_ONE / range) << 16) |
                     ((u32)((FOG_ONE - fog_near * 256) / range) & 0xffff);
    }
    GFX(SET_FOG_COLOR, ((u32)fog_red << 24) | ((u32)fog_green << 16) | ((u32)fog_blue << 8) | 0xff);
    cached_light_scale = 1.0f;
    if (player_count < 3) {
        cached_light = 0;
        GFX(SET_LIGHT_COUNT, TWO_LIGHTS);
        GFX(LOAD_LIGHT_1, variant_light()->first);
        GFX(LOAD_LIGHT_2, variant_light()->second);
        GFX(LOAD_LIGHT_3, variant_light());
    } else {
        cached_light = 2;
        GFX(SET_LIGHT_COUNT, ONE_LIGHT);
        GFX(LOAD_LIGHT_1, variant_light()->first);
        GFX(LOAD_LIGHT_2, variant_light());
    }
}

static void emit_viewport(void) {
    switch ((u16)player_count) {
    case 0:
    case 1:
        GFX(RUN_LIST, LIST_VIEW_FULL);
        break;
    case 2:
        if (split_layout != 0) {
            GFX(RUN_LIST, viewport == 1 ? LIST_VIEW_LEFT : LIST_VIEW_RIGHT);
        } else if (racers[viewport].pit_view == 0) {
            GFX(RUN_LIST, viewport == 1 ? LIST_VIEW_TOP : LIST_VIEW_BOTTOM);
        } else {
            GFX(RUN_LIST, viewport == 1 ? LIST_VIEW_TOP_PIT : LIST_VIEW_BOTTOM_PIT);
        }
        break;
    case 3:
    case 4:
        GFX(RUN_LIST, quarter_view_lists[viewport]);
        break;
    default:
        break;
    }
}

/* The view matrix of this frame's viewport, then the world geometry list. */
static void emit_view_matrix(void) {
    GFX(MULTIPLY_PROJECTION, rsp_address(this_view_matrix));
    GFX(RUN_LIST, LIST_SCENE_MODES);
}

/* A viewport in the pit view looks at its own pit box: record 1 or 2, or 1 or
 * 0 facing the other way on a reversed circuit. */
static void draw_pit_view(void) {
    const PitPlace *place;
    if (race_reversed == 0) {
        scratch_vehicle = viewport;
        scratch_angle = pit_place(race_circuit, scratch_vehicle)->heading;
    } else {
        scratch_vehicle = (s16)(2 - viewport);
        scratch_angle = (f32)((f64)pit_place(race_circuit, scratch_vehicle)->heading + HALF_TURN);
    }
    sine = sine_of(scratch_angle);
    cosine = cosine_of(scratch_angle);
    place = pit_place(race_circuit, scratch_vehicle);
    place_pit_scene(place->x, place->y, place->z, sine, cosine, viewport - 1);
}

static void draw_player_view(void) {
    viewport_vehicle = vehicle_of_channel[viewport];
    now_channel = viewport;
    update_race_camera();
    emit_viewport();
    GFX(RUN_LIST, LIST_PLAIN_MODES);
    lambo_flow_seam(FLOW_SEAM_SKY_BEGIN);
    if (player_count != 2) {
        GFX(LOAD_PROJECTION, rsp_address(task_matrices));
    } else {
        GFX(LOAD_PROJECTION, rsp_address(split_projection(viewport)));
    }
    if (lambo_flow_sky_visible(player_count < 3)) draw_sky();
    lambo_flow_seam(FLOW_SEAM_SKY_END);
    emit_view_matrix();
    draw_scene(static_tail);
    if (racers[viewport].pit_view != 0) {
        draw_pit_view();
    } else if (player_count < 3 && pause_menu != PAUSE_WATCH) {
        draw_skid_marks();
    }
    draw_scene(moving_tail);
    draw_ghost_car();
    /* Smoke and marks are of now, and a replay shows another time. */
    if (player_count < 3 && pause_menu != PAUSE_WATCH) {
        draw_smoke(0);
        draw_smoke(viewport);
    }
    lambo_flow_seam(FLOW_SEAM_CAMERA_OVERLAY);
}

static void draw_views(void) {
    task_view = 0;
    for (viewport = 1; viewport <= player_count; ++viewport) {
        draw_player_view();
        task_view += 1;
    }
    if (player_count == 3) {
        GFX(RUN_LIST, LIST_VIEW_FULL);
        GFX(RUN_LIST, LIST_PLAIN_MODES);
        lambo_flow_seam(FLOW_SEAM_PANEL_BEGIN);
        GFX(RUN_LIST, LIST_BLACKEN_LAST_QUARTER);
    }
    lambo_flow_seam(FLOW_SEAM_PANEL_END);
}

/* With no players one full-screen view uses racer 1's body. */
static void draw_spectator_view(void) {
    task_view = 0;
    now_channel = 1;
    viewport = 1;
    viewport_vehicle = vehicle_of_channel[viewport];
    update_race_camera();
    GFX(RUN_LIST, LIST_VIEW_FULL);
    GFX(RUN_LIST, LIST_PLAIN_MODES);
    lambo_flow_seam(FLOW_SEAM_SKY_BEGIN);
    GFX(LOAD_PROJECTION, rsp_address(task_matrices));
    draw_sky();
    lambo_flow_seam(FLOW_SEAM_SKY_END);
    emit_view_matrix();
    draw_scene(static_tail);
    draw_skid_marks();
    draw_scene(moving_tail);
    draw_smoke(0);
    draw_smoke(viewport);
}

static void finish_race_update(void) {
    update_skid_marks();
    if (race_phase == PHASE_RACING && pause_menu == 0) rank_racers();
    run_pause_state();
    run_race_phase();
}

static void draw_race(s32 is_watched) {
    build_projections();
    emit_environment();
    drawn_count = 0;
    if (player_count != 0) draw_views();
    else draw_spectator_view();
    if (player_count < 2 && race_circuit != 4) draw_lens_flare();
    lambo_flow_seam(FLOW_SEAM_CAMERA_OVERLAY);
    if (!is_watched) draw_mirror();
    lambo_flow_seam(FLOW_SEAM_VIEWS_END);
    draw_race_hud();
}

#ifndef LAMBO_GUEST_VANILLA
void finish_picture(void);      /* guest/game_states.c */

static void draw_tick(void) {
    raise_cars();
    update_car_shadows();
    draw_race(0);
    ++tick_pictures;
    finish_picture();
    ticks_undrawn = 0;
    lower_cars();
}

/* One tick, in the order of update_race() and run_race_frame(). */
void run_race_tick(void) {
    ++ticks_undrawn;
    /* The cars' shadows go into the matrices of the next picture. */
    if (is_last_tick()) begin_task();
    if (is_first_tick()) {
        start_vehicles();
    } else {
        continue_vehicles(static_tail);
        continue_vehicles(moving_tail);
    }
    if (is_last_tick()) {
        update_rumble();
        update_nearest_engine();
    }
    resolve_car_contacts();
    if (is_last_tick()) {
        update_puff_lists();
        update_pace_control();
        finish_race_update();
        draw_tick();
    } else if (has_picture() && tasks_in_flight < TICK_SLOTS) {
        begin_task();
        draw_tick();
    }
    close_tick();
}
#endif

__attribute__((section(".recomp_patch")))
void run_race_frame(void) {
    /* The host has put every car where it was. Only the picture is made. */
    const s32 is_watched = lambo_watch(WATCH_FRAME) != 0.0f;
#ifndef LAMBO_GUEST_VANILLA
    open_update();
    if (tick_shift != 0) {
        run_race_tick();
        return;
    }
#endif
    begin_task();
    if (is_watched) {
        update_car_shadows();
    } else {
        update_race();
        finish_race_update();
    }
    draw_race(is_watched);
}
