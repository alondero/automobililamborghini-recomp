#include "race_world.h"

/* Recovered USA menu button handlers, runtime 0x8003DA80..0x8003F4EC and
 * 0x800408C0..0x80041014. The menu tables in ROM 0x149AF0..0x14AA50 hold their
 * addresses, and the menu input body calls them. Each changes one setting or
 * opens another screen. Evidence: docs/menu-code-source.md. */

/* Opens a screen by number, or leaves the menus. */
void save_records_and_leave(void);
void set_music_volume(s32 volume);
s32 enter_best_race_time(s32 player);      /* rank of a time trial record, or -1 */
s32 enter_best_championship_time(s32 player);      /* rank among the best races, or -1 */

enum {
    SCREEN_SAVE_PROMPT = 1, SCREEN_MODE = 2, SCREEN_TIME_TRIAL = 3, SCREEN_RECORDS = 7,
    SCREEN_PLAYERS_DONE = 12, SCREEN_FIRST_CAR = 20,
};

/* The setting an on/off button points at. */
typedef struct {
    u8 unknown_00[8];
    s16 *setting;
    u8 unknown_0c[0x14];
} MenuItem;
_Static_assert(sizeof(MenuItem) == 0x20, "MenuItem stride");
#define menu_items (*(MenuItem **)0x80098588u)
#define menu_cursor S16_AT(0x8009858cu)

#define laps_now chosen_laps[0]

/* A championship the player edits. Rounds count from 1. */
#define ROUNDS_MAX 12
#define default_circuit S16S(0x80120b90u)
#define to_round second_index
#define from_round row

/* Menu history and the slide between screens. */
#define D_80098594 S16_AT(0x80098594u)
#define D_8009859A S16_AT(0x8009859au)

#define PERCENT_UP F64_AT(0x8008e2e8u)      /* 0.01 */
#define PERCENT_DOWN F64_AT(0x8008e2f0u)    /* 0.01 */

/* The controller page: one port at a time, and the items that depend on it. */
#define port_scheme ((u16 *)0x800a3a10u)
#define port_rumble ((u16 *)0x800a3a18u)
#define item_connected S16_AT(0x801eaba2u)      /* 0 shows the item, -1 hides it */
#define item_scheme_setting U32_AT(0x801eabc8u)
#define item_port_text S16_AT(0x801eabfau)
#define item_rumble S16_AT(0x801eac02u)
#define item_rumble_setting U32_AT(0x801eac28u)

#define name_length S16_AT(0x800985bcu)
#define entered_name(player) ((u8 *)(0x800a4819u + (u32)((s32)(player) * 13)))

#define BUTTON __attribute__((noinline, section(".recomp_patch")))

BUTTON void unused_menu_button(void) { scratch = 0; }

BUTTON void toggle_setting_button(void) { *menu_items[menu_cursor].setting ^= 1; }

/* Number of players. Three and four always run a single race. */
BUTTON void one_player_button(void) {
    player_count = 1;
    change_screen(SCREEN_MODE);
}

BUTTON void two_players_button(void) {
    player_count = 2;
    change_screen(SCREEN_MODE);
}

BUTTON void three_players_button(void) {
    player_count = 3;
    race_mode = MODE_SINGLE_RACE;
    change_screen(SCREEN_PLAYERS_DONE);
}

BUTTON void four_players_button(void) {
    player_count = 4;
    race_mode = MODE_SINGLE_RACE;
    change_screen(SCREEN_PLAYERS_DONE);
}

BUTTON void options_button(void) { change_screen(4); }

static void stop_flashing(void) {
    for (s32 i = 4; i >= 0; --i) record_blink[i] = 0;
}

BUTTON void records_button(void) {
    stop_flashing();
    change_screen(SCREEN_RECORDS);
}

BUTTON void arcade_button(void) {
    race_mode = MODE_ARCADE;
    change_screen(11);
}

BUTTON void single_race_button(void) {
    race_mode = MODE_SINGLE_RACE;
    change_screen(9);
}

BUTTON void championship_button(void) {
    race_mode = MODE_CHAMPIONSHIP;
    change_screen(10);
}

BUTTON void time_trial_button(void) {
    race_mode = MODE_TIME_TRIAL;
    change_screen(SCREEN_TIME_TRIAL);
}

/* On to the car selection, which starts with the first player. */
BUTTON void start_car_selection(void) {
    viewport = 1;
    change_screen(player_count < 2 ? 13 : 14);
}

/* Laps of a single race: 3 to 30, in steps of 3. */
BUTTON void more_laps_button(void) {
    laps_now += 3;
    if (laps_now > 30) laps_now = 30;
}

BUTTON void fewer_laps_button(void) {
    laps_now -= 3;
    if (laps_now < 3) laps_now = 3;
}

/* The two arcade circuits. */
BUTTON void first_arcade_circuit_button(void) {
    race_circuit = 0;
    start_car_selection();
}

BUTTON void second_arcade_circuit_button(void) {
    race_circuit = 3;
    start_car_selection();
}

/* The championship editor. */
BUTTON void next_round_button(void) {
    ++race_round;
    if (race_round > championship_rounds) race_round = championship_rounds;
}

BUTTON void previous_round_button(void) {
    --race_round;
    if (race_round <= 0) race_round = 1;
}

BUTTON void next_round_circuit_button(void) {
    ++chosen_circuit[race_round];
    if (chosen_circuit[race_round] >= 6) chosen_circuit[race_round] = 0;
    saved_result = 1;
}

BUTTON void previous_round_circuit_button(void) {
    --chosen_circuit[race_round];
    if (chosen_circuit[race_round] < 0) chosen_circuit[race_round] = 5;
    saved_result = 1;
}

BUTTON void more_round_laps_button(void) {
    chosen_laps[race_round] += 3;
    if (chosen_laps[race_round] > 30) chosen_laps[race_round] = 30;
    saved_result = 1;
}

BUTTON void fewer_round_laps_button(void) {
    chosen_laps[race_round] -= 3;
    if (chosen_laps[race_round] < 3) chosen_laps[race_round] = 3;
    saved_result = 1;
}

BUTTON void round_pit_stops_button(void) {
    chosen_pit_stops[race_round] ^= 1;
    saved_result = 1;
}

BUTTON void round_direction_button(void) {
    chosen_reversed[race_round] ^= 1;
    saved_result = 1;
}

static void copy_round(void) {
    chosen_circuit[to_round] = chosen_circuit[from_round];
    chosen_laps[to_round] = chosen_laps[from_round];
    chosen_pit_stops[to_round] = chosen_pit_stops[from_round];
    chosen_reversed[to_round] = chosen_reversed[from_round];
}

/* The add or remove button went away, so its item fades to the other state. */
static void change_edit_state(s16 state) {
    menu_next_item = state;
    menu_highlight = 255;
    menu_highlight_step = -8;
}

/* Adds a round after this one, on the next circuit. */
BUTTON void add_round_button(void) {
    to_round = championship_rounds + 1;
    for (from_round = championship_rounds; from_round > race_round; --from_round) {
        copy_round();
        --to_round;
    }
    ++race_round;
    chosen_circuit[race_round] = chosen_circuit[race_round - 1] + 1;
    if (chosen_circuit[race_round] >= 6) chosen_circuit[race_round] = 0;
    chosen_laps[race_round] = 6;
    chosen_pit_stops[race_round] = 1;
    chosen_reversed[race_round] = 0;
    ++championship_rounds;
    if (championship_rounds == ROUNDS_MAX) change_edit_state(2);
    saved_result = 1;
}

/* Removes this round. */
BUTTON void remove_round_button(void) {
    from_round = race_round + 1;
    for (to_round = race_round; to_round <= ROUNDS_MAX; ++to_round) {
        copy_round();
        ++from_round;
    }
    --championship_rounds;
    if (race_round > championship_rounds) --race_round;
    if (championship_rounds == 3) change_edit_state(1);
    saved_result = 1;
}

/* The default championship: six championship_rounds of six laps. Boot calls it too. */
BUTTON void set_default_championship(void) {
    championship_rounds = 6;
    saved_result = 0;
    for (counter = 1; counter <= 6; ++counter) {
        chosen_circuit[counter] = default_circuit[counter];
        chosen_laps[counter] = 6;
        chosen_reversed[counter] = 0;
        chosen_pit_stops[counter] = 1;
    }
    race_round = 1;
}

BUTTON void open_car_selection_button(void) { change_screen(viewport + SCREEN_FIRST_CAR); }

/* Back to the screen before this one. */
BUTTON void back_button(void) {
    if (menu_depth == 0) return;
    --menu_depth;
    menu_next = menu_history[menu_depth];
    menu_history[menu_depth] = -1;
    menu_screen_step = -32;
    menu_highlight_step = 0;
    menu_highlight = 0;
    D_80098594 = 255;
    D_8009859A = 0;
}

BUTTON void open_screen_5_button(void) { change_screen(5); }
BUTTON void open_screen_6_button(void) { change_screen(6); }
BUTTON void open_screen_8_button(void) { change_screen(8); }

BUTTON void leave_records_button(void) {
    stop_flashing();
    if (save_needed != 0) save_records_and_leave();
    else change_screen(SCREEN_SAVE_PROMPT);
}

BUTTON void save_records_button(void) {
    stop_flashing();
    save_needed = 1;
    save_records_and_leave();
}

/* The pages of the records. */
BUTTON void previous_record_page_button(void) {
    --record_page;
    if (record_page < 0) record_page = 29;
    stop_flashing();
}

BUTTON void next_record_page_button(void) {
    ++record_page;
    if (record_page >= 30) record_page = 0;
    stop_flashing();
}

/* Volumes, in steps of 5 percent. A step of the effect volume plays a sound. */
static void apply_music_volume(f64 percent) {
    scratch = (s16)(s32)((f64)(f32)track_volume[music_track] * ((f64)(f32)music_volume * percent));
    set_music_volume(scratch);
}

BUTTON void music_volume_up_button(void) {
    music_volume += 5;
    if (music_volume > 100) music_volume = 100;
    apply_music_volume(PERCENT_UP);
}

BUTTON void music_volume_down_button(void) {
    music_volume -= 5;
    if (music_volume < 0) music_volume = 0;
    apply_music_volume(PERCENT_DOWN);
}

BUTTON void effect_volume_up_button(void) {
    effects_volume += 5;
    if (effects_volume > 100) effects_volume = 100;
    play_sound(29, 1.0f, 24000, CENTER_PAN, 0);
}

BUTTON void effect_volume_down_button(void) {
    effects_volume -= 5;
    if (effects_volume < 0) effects_volume = 0;
    play_sound(29, 1.0f, 24000, CENTER_PAN, 0);
}

/* Control scheme 2 has no rumble choice. */
BUTTON void control_scheme_button(void) {
    port_scheme[shown_port] ^= 3;
    if (port_scheme[shown_port] == 1) {
        item_rumble = 0;
    } else {
        item_rumble = -1;
        port_rumble[shown_port] = 0;
    }
}

BUTTON void rumble_button(void) { port_rumble[shown_port] ^= 1; }

static void show_port(void) {
    item_port_text = shown_port + 37;
    item_scheme_setting = (u32)&port_scheme[shown_port];
    item_rumble_setting = (u32)&port_rumble[shown_port];
    item_connected = connected_ports & (1 << shown_port) ? 0 : -1;
    item_rumble = port_scheme[shown_port] == 1 ? 0 : -1;
}

BUTTON void previous_controller_button(void) {
    --shown_port;
    if (shown_port < 0) shown_port = 3;
    show_port();
}

BUTTON void next_controller_button(void) {
    ++shown_port;
    if (shown_port >= 4) shown_port = 0;
    show_port();
}

/* Name entry: the space and rub-out keys. */
BUTTON void name_space_button(void) {
    entered_name(viewport)[name_length] = ' ';
    ++name_length;
    entered_name(viewport)[name_length] = 0;
}

BUTTON void name_rub_out_button(void) {
    if (name_length != 0) --name_length;
    entered_name(viewport)[name_length] = 0;
}

/* Continue buttons after a race. */
BUTTON void continue_after_race_button(void) {
    shared_pads = 0;
    if (race_mode == MODE_CHAMPIONSHIP) change_screen(26);
    else if (player_count < 3) save_records_and_leave();
    else change_screen(28);
}

static void flash_row(s16 rank) {
    record_blink[rank] = 180;
}

/* Time trial results: files the times, then shows the page if one made it. */
#define rank_one corner_a
#define rank_two corner_b
#define SHORT_CIRCUITS 5

BUTTON void time_trial_results_button(void) {
    shared_pads = 0;
    if (race_circuit < SHORT_CIRCUITS) saved_progress |= race_difficulty == 0 ? 4 : 8;
    else saved_progress |= race_difficulty == 0 ? 0x10 : 0x20;
    save_needed = 1;
    if (player_count < 2) {
        rank_one = enter_best_race_time(0);
        if (rank_one < 0) {
            save_records_and_leave();
            return;
        }
        change_screen(SCREEN_RECORDS);
        record_page = race_difficulty + (race_circuit < SHORT_CIRCUITS ? 12 : 14);
        flash_row(rank_one);
        return;
    }
    /* The second player's time is not filed when the first one's made it. */
    rank_one = enter_best_race_time(0);
    if (rank_one < 0) {
        rank_two = enter_best_race_time(1);
        if (rank_two < 0) {
            save_records_and_leave();
            return;
        }
    }
    change_screen(SCREEN_RECORDS);
    record_page = race_difficulty + (race_circuit < SHORT_CIRCUITS ? 12 : 14);
    if (rank_one >= 0) flash_row(rank_one);
    if (rank_two >= 0) flash_row(rank_two);
}

/* Championship results. An edited championship is not filed on a record page. */
BUTTON void championship_results_button(void) {
    shared_pads = 0;
    saved_progress |= race_difficulty == 0 ? 1 : 2;
    save_needed = 1;
    if (player_count < 2) {
        scratch = enter_best_championship_time(0);
        if (scratch < 0 || saved_result != 0) {
            save_records_and_leave();
            return;
        }
        change_screen(SCREEN_RECORDS);
        record_page = race_difficulty + 16;
        flash_row(scratch);
        return;
    }
    rank_one = enter_best_championship_time(0);
    if (rank_one < 0) {
        rank_two = enter_best_championship_time(1);
        if (rank_two < 0) {
            save_records_and_leave();
            return;
        }
    }
    if (saved_result != 0) {
        save_records_and_leave();
        return;
    }
    change_screen(SCREEN_RECORDS);
    record_page = race_difficulty + 16;
    if (rank_one >= 0) flash_row(rank_one);
    if (rank_two >= 0) flash_row(rank_two);
}

BUTTON void results_to_menu_button(void) {
    shared_pads = 0;
    change_screen(SCREEN_PLAYERS_DONE);
}

BUTTON void results_save_and_leave_button(void) {
    shared_pads = 0;
    save_records_and_leave();
}
