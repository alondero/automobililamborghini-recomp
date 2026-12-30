#include "menu_input.h"
#include "pak_state.h"
#include "race_world.h"
/* Camera tables in race_world.h; fields of MenuState here. */
#undef target_x
#undef target_y

/* Recovered USA menu screen setup, set_up_menu_screen, runtime
 * 0x8003C184..0x8003DA80 (ROM 0x3CD84..0x3E680). The menu input handler and
 * the results screens call it once when a screen opens. It empties the object
 * pools, places the panel and prepares the screen's items, its car model, or
 * the standings and gaps it shows.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define NONE (-1)

#define FIRST_CONTROLLER_WORD 37

#define REVERSE_OPEN 0x2
#define player_letter(player, index) player_name(player)[index]


/* Championship standings, by channel, and three- and four-player results. */
#define PAID_PLACES 6
#define candidate viewport_port
#define COUNTED 300                             /* taken from racers already placed */
#define place_times ((RaceTime *)0x80098ea0u)           /* by place, then gaps */
#define NO_FINISH 60                            /* minutes of a car without a time */

void reset_scene_pools(void);                       /* empty every object pool */
s32 spawn_car(u32 model, s32 flags, s32 category, u32 texture, u32 reflection_model, s32 parent,
                  f32 x, f32 y, f32 z, s32 rotation_x, s32 rotation_y, s32 rotation_z, f32 heading);
void total_championship_time(s32 player);                 /* a player's championship time */

static void panel(s16 left, s16 top, s16 right, s16 bottom) {
    menu_state.left = left;
    menu_state.top = top;
    menu_state.right = right;
    menu_state.bottom = bottom;
}

static void enable(volatile MenuItem *item, s32 available) {
    item->availability = available ? 0 : -1;
}

/* Reverse tracks are earned, or opened by the port's cheat. */
static void enable_reverse(volatile MenuItem *item) {
    enable(item, (saved_progress & REVERSE_OPEN) || lambo_get_reverse_tracks());
}

static void player_screen(void) {
    panel(52, 96, 268, 224);
    counter = 0;
    fourth_index = 1;
    while (connected_ports & fourth_index) {
        PLAYER_ITEMS[counter].availability = 0;
        ++counter;
        fourth_index = (s16)(fourth_index << 1);
    }
    while (counter < 4) {
        PLAYER_ITEMS[counter].availability = -1;
        ++counter;
    }
    menu_state.history_depth = 0;
    menu_state.history[0] = -1;
    menu_state.logo = 256;
}

static void mode_screen(void) {
    panel(92, 64, 228, 216);
    for (counter = 0; counter < 4; ++counter)
        for (s32 place = 3; place >= 0; --place) place_counts(counter)[place] = 0;
    if (menu_state.logo != 0) menu_state.logo_delta = -10;
    enable(&MODE_ITEMS[MODE_TIME_TRIALS], player_count < 2);
}

static void circuit_screen(void) {
    panel(56, 34, 264, 222);
    if (player_count >= 3 && chosen_circuit[0] >= 3) chosen_circuit[0] = 0;
    enable_reverse(&CIRCUIT_ITEMS[CIRCUIT_DIRECTION]);
}

/* The items show the first round. */
static void championship_screen(void) {
    panel(24, 16, 296, 230);
    race_round = 1;
    CHAMPIONSHIP_ITEMS[ROUND_LAPS].value = &chosen_laps[1];
    CHAMPIONSHIP_ITEMS[ROUND_PIT_STOPS].value = &chosen_pit_stops[1];
    CHAMPIONSHIP_ITEMS[ROUND_PIT_STOPS_VALUE].value = &chosen_pit_stops[1];
    CHAMPIONSHIP_ITEMS[ROUND_DIRECTION].value = &chosen_reversed[1];
    CHAMPIONSHIP_ITEMS[ROUND_DIRECTION_VALUE].value = &chosen_reversed[1];
    enable_reverse(&CHAMPIONSHIP_ITEMS[ROUND_DIRECTION]);
}

/* Spawns car model scratch_vehicle in front of a camera at the origin. */
static void show_car(f32 x, f32 y, f32 z, s32 rotation_y) {
    for (counter = 0; counter < 5; ++counter) {
        camera_distance[counter] = 900;
        camera_forward_x[counter] = 0.0f;
        camera_forward_z[counter] = -1.0f;
        camera_y[counter] = 0.0f;
        camera_x[counter] = camera_y[counter];
        camera_z[counter] = 5.0f;
    }
    /* The spawner reads the number of players. */
    const s16 players = player_count;
    player_count = 1;
    const CarModel *const model = &car_models[scratch_vehicle];
    spawn_car((u32)model->body, OBJECT_FIXED, model->category, model->texture, (u32)model->reflection, NONE,
                  x, y, z, 15, rotation_y, 0, 0.0f);
    vehicles[last_object].turns = 0;
    player_count = players;
}

static void car_screen(void) {
    race_round = 0;
    for (counter = 0; counter < 8; ++counter) category_open[counter] = 0;
    ++category_open[0];
    ++category_open[4];
    if (saved_progress & 0x04) ++category_open[1];
    if (saved_progress & 0x10) ++category_open[7];
    if (saved_progress & 0x08) ++category_open[2];
    if (saved_progress & 0x20) ++category_open[6];
    if (saved_progress & 0x01) ++category_open[5];
    if (saved_progress & 0x02) ++category_open[3];
    if (menu_state.screen >= 14) {
        menu_state.port = (s16)(menu_state.screen - 14);
        viewport = (s16)(menu_state.port + 1);
    } else {
        menu_state.port = 0;
        viewport = 1;
    }
    CAR_ITEMS[CAR_GEARBOX_VALUE].value = &chosen_manual_gearbox[viewport - 1];
    CAR_ITEMS[CAR_GEARBOX].value = CAR_ITEMS[CAR_GEARBOX_VALUE].value;
    panel(44, 32, 276, 224);
    default_rows = shadow_shape;
    scratch_vehicle = model_of_player[viewport];
    show_car(0.0f, 10.0f, -500.0f, 0);
}

static void victory_screen(void) {
    panel(32, 16, 288, 228);
    default_rows = shadow_shape;
    menu_port = (s16)(victory_player - 1);
    scratch_vehicle = model_of_player[menu_port + 1];
    show_car(20.0f, 0.0f, -350.0f, -30);
}

static void options_screen(void) {
    panel(36, 20, 284, 224);
    enable(&OPTION_ITEMS[OPTION_SAVE], save_needed != 0 || records_settled != 0 ||
                             save_port >= 0);
    if (menu_state.logo != 0) menu_state.logo_delta = -20;
}

static void controller_screen(void) {
    panel(48, 74, 272, 220);
    const s16 port = shown_port;
    enable(&CONTROLLER_ITEMS[CONTROLLER_TYPE], connected_ports & (1 << (port & 31)));
    enable(&CONTROLLER_ITEMS[CONTROLLER_STEERING], control_scheme(port) == SCHEME_CONTROLLER);
    CONTROLLER_ITEMS[CONTROLLER_SOCKET].choice[0] = (s16)(port + FIRST_CONTROLLER_WORD);
    CONTROLLER_ITEMS[CONTROLLER_TYPE_VALUE].value = (volatile s16 *)&control_scheme(port);
    CONTROLLER_ITEMS[CONTROLLER_STEERING_VALUE].value = (volatile s16 *)&semi_analog(port);
}

static void name_screen(void) {
    panel(44, 32, 276, 220);
    viewport = (s16)(menu_state.screen - 20);
    menu_state.cursor_x = 160;
    lambo_name_seed();
    for (menu_state.name_length = 0; player_letter(viewport, menu_state.name_length) != 0;)
        ++menu_state.name_length;
}

static void results_panel(void) {
    panel(40, 16, 280, 224);
    shared_pads = 1;
}

/* Adds the points of the last round, then places every racer by points. The
 * port pays only the six places that the points table has. */
static void standings_screen(void) {
    for (counter = 1; counter <= field_size; ++counter) {
        for (now_channel = 1; now_channel <= field_size; ++now_channel)
            if (racers[now_channel].place == counter) break;
        standing_points[now_channel] = (s16)(standing_points[now_channel] +
            (counter <= PAID_PLACES ? points_of_place[counter] : 0));
    }
    for (counter = 1; counter <= field_size; ++counter) {
        third_index = 0;
        for (candidate = field_size; candidate > 0; --candidate) {
            if (standing_points[candidate] < third_index) continue;
            third_index = standing_points[candidate];
            row = candidate;
        }
        standing_points[row] = (s16)(standing_points[row] - COUNTED);
        standing_place[row] = counter;
    }
    for (counter = 1; counter <= field_size; ++counter)
        standing_points[counter] = (s16)(standing_points[counter] + COUNTED);
    results_panel();
}

/* Leaves the first of four players in this place in counter. */
static void find_place(s32 place) {
    for (counter = 1; counter < 5; ++counter)
        if (racers[counter].place == place) break;
}

static void gaps_screen(void) {
    for (s32 place = 0; place < 3; ++place) {
        find_place(place + 1);
        place_times[place] = race_times[counter - 1];
        ++place_counts(counter - 1)[place];
    }
    find_place(4);
    if (counter < 5) {
        if (racers[counter].lap > lap_count)
            place_times[3] = race_times[counter - 1];
        else
            place_times[3].part[MINUTES] = NO_FINISH;
    }
    ++place_counts(counter - 1)[3];

    for (counter = 1; counter < 4; ++counter) {
        RaceTime *const gap = &place_times[counter];
        if (gap->part[MINUTES] >= NO_FINISH) continue;
        for (s32 part = TICKS; part > MINUTES; --part) {
            gap->part[part] = (s16)(gap->part[part] - place_times[0].part[part]);
            if (gap->part[part] >= 0) continue;
            gap->part[part] = (s16)(gap->part[part] + 60);
            --gap->part[part - 1];
        }
        gap->part[MINUTES] = (s16)(gap->part[MINUTES] - place_times[0].part[MINUTES]);
        if (gap->part[MINUTES] < 0) gap->part[MINUTES] = NO_FINISH;
    }
}

static void championship_times(void) {
    if (player_count >= 3) {
        gaps_screen();
    } else {
        for (counter = 0; counter < player_count; ++counter) total_championship_time(counter);
    }
    results_panel();
}

__attribute__((section(".recomp_patch")))
void set_up_menu_screen(void) {
    menu_state.screen = menu_state.next_screen;
    menu_state.highlight_delta = 0;
    menu_state.highlight = 0;
    menu_state.next_item = 0;
    menu_state.screen_delta = 32;
    reset_scene_pools();
    if (menu_state.screen == 30 && answer_automatic_prompt() && menu_state.next_screen >= 0) {
        menu_state.screen = menu_state.next_screen;
        menu_state.highlight_delta = 0;
        menu_state.highlight = 0;
        menu_state.next_item = 0;
        menu_state.screen_delta = 32;
        reset_scene_pools();
    }
    switch (menu_state.screen) {
    case 1: player_screen(); break;
    case 2: mode_screen(); break;
    case 3: panel(56, 40, 264, 216); enable_reverse(&TIME_TRIAL_ITEMS[TIME_TRIAL_DIRECTION]); break;
    case 4: panel(82, 71, 238, 216); break;
    case 5: panel(52, 60, 268, 226); break;
    case 6: panel(52, 85, 268, 210); break;
    case 7: options_screen(); break;
    case 8: controller_screen(); break;
    case 9: panel(56, 16, 264, 230); enable_reverse(&ARCADE_ITEMS[ARCADE_DIRECTION]); break;
    case 10: championship_screen(); break;
#ifndef LAMBO_GUEST_VANILLA
    case ARCADE_SERIES_SCREEN: panel(24, 40, 296, 230); break;
#else
    case ARCADE_SERIES_SCREEN: panel(24, 40, 296, 208); break;
#endif
    case 12: circuit_screen(); break;
    case 13: case 14: case 15: case 16: case 17: car_screen(); break;
    case 18:
        selected_note = 0;
        /* fall through */
    case 19: case 20: panel(16, 16, 304, 228); menu_state.logo = 256; break;
    case 21: case 22: case 23: case 24: name_screen(); break;
    case 25: case 27: championship_times(); break;
    case 26: standings_screen(); break;
    case 28: results_panel(); break;
    case 29: victory_screen(); break;
    case 30: case 31: panel(16, 55, 304, 200); menu_state.logo = 256; break;
    }
}
