#include "race_world.h"

/* Recovered USA menu button handlers, runtime 0x8003DA80..0x8003F4EC and
 * 0x800408C0..0x80041014. The menu tables in ROM 0x149AF0..0x14AA50 hold their
 * addresses, and the menu input body calls them. Each changes one setting or
 * opens another screen. Evidence: docs/menu-code-source.md. */

/* Opens a screen by number, or leaves the menus. */
void func_800383A8(s32 screen);
void func_80050274(void);
void func_80067720(s32 volume);
s32 func_80040868(s32 player);      /* rank of a time trial record, or -1 */
s32 func_800401F0(s32 player);      /* rank among the best races, or -1 */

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

#define circuit_now S16_AT(0x800ce794u)
#define laps_now S16_AT(0x800ce6e0u)

/* A championship the player edits. Rounds count from 1. */
#define ROUNDS_MAX 12
#define rounds S16_AT(0x800ce6b6u)
#define championship_edited S16_AT(0x800ce6b8u)
#define round_circuit S16S(0x800ce6c0u)
#define round_laps S16S(0x800ce6e0u)
#define round_reversed S16S(0x800ce700u)
#define round_pits S16S(0x800ce720u)
#define default_circuit S16S(0x80120b90u)
#define to_round D_800986F8
#define from_round row

/* Menu history and the slide between screens. */
#define menu_depth S16_AT(0x80098564u)
#define menu_history S16S(0x80098568u)
#define menu_next S16_AT(0x80098562u)
#define edit_state S16_AT(0x8009858eu)
#define fade S16_AT(0x80098592u)
#define D_80098594 S16_AT(0x80098594u)
#define fade_out_step S16_AT(0x80098596u)
#define fade_step S16_AT(0x80098598u)
#define D_8009859A S16_AT(0x8009859au)

#define record_table S16_AT(0x800985d8u)    /* the record page shown, 0..29 */
#define record_flash S16S(0x800985e0u)      /* updates each row still flashes */
#define save_needed S16_AT(0x800a3a58u)
#define D_800A3A28 S16_AT(0x800a3a28u)
#define saved_records U16_AT(0x800a4170u)

#define music_volume S16_AT(0x800a2be0u)
#define effect_volume S16_AT(0x800a2be2u)
#define music_track S16_AT(0x800a2be4u)
#define track_volume S16S(0x80088e3cu)
#define PERCENT_UP F64_AT(0x8008e2e8u)      /* 0.01 */
#define PERCENT_DOWN F64_AT(0x8008e2f0u)    /* 0.01 */

/* The controller page: one port at a time, and the items that depend on it. */
#define option_port S16_AT(0x80089a90u)
#define port_scheme ((u16 *)0x800a3a10u)
#define port_rumble ((u16 *)0x800a3a18u)
#define ports_connected U8_AT(0x800a39d8u)
#define item_connected S16_AT(0x801eaba2u)      /* 0 shows the item, -1 hides it */
#define item_scheme_setting U32_AT(0x801eabc8u)
#define item_port_text S16_AT(0x801eabfau)
#define item_rumble S16_AT(0x801eac02u)
#define item_rumble_setting U32_AT(0x801eac28u)

#define name_length S16_AT(0x800985bcu)
#define entered_name(player) ((u8 *)(0x800a4819u + (u32)((s32)(player) * 13)))

#define BUTTON __attribute__((noinline, section(".recomp_patch")))

BUTTON void func_8003E680(void) { scratch = 0; }

BUTTON void func_8003E698(void) { *menu_items[menu_cursor].setting ^= 1; }

/* Number of players. Three and four always run a single race. */
BUTTON void func_8003E6D0(void) {
    player_count = 1;
    func_800383A8(SCREEN_MODE);
}

BUTTON void func_8003E704(void) {
    player_count = 2;
    func_800383A8(SCREEN_MODE);
}

BUTTON void func_8003E738(void) {
    player_count = 3;
    race_mode = MODE_SINGLE_RACE;
    func_800383A8(SCREEN_PLAYERS_DONE);
}

BUTTON void func_8003E778(void) {
    player_count = 4;
    race_mode = MODE_SINGLE_RACE;
    func_800383A8(SCREEN_PLAYERS_DONE);
}

BUTTON void func_8003E7B8(void) { func_800383A8(4); }

static void stop_flashing(void) {
    for (s32 i = 4; i >= 0; --i) record_flash[i] = 0;
}

BUTTON void func_8003E7E0(void) {
    stop_flashing();
    func_800383A8(SCREEN_RECORDS);
}

BUTTON void func_8003E874(void) {
    race_mode = MODE_ARCADE;
    func_800383A8(11);
}

BUTTON void func_8003E8A8(void) {
    race_mode = MODE_SINGLE_RACE;
    func_800383A8(9);
}

BUTTON void func_8003E8DC(void) {
    race_mode = MODE_CHAMPIONSHIP;
    func_800383A8(10);
}

BUTTON void func_8003E910(void) {
    race_mode = MODE_TIME_TRIAL;
    func_800383A8(SCREEN_TIME_TRIAL);
}

/* On to the car selection, which starts with the first player. */
BUTTON void func_8003E940(void) {
    viewport = 1;
    func_800383A8(player_count < 2 ? 13 : 14);
}

/* Laps of a single race: 3 to 30, in steps of 3. */
BUTTON void func_8003EAD0(void) {
    laps_now += 3;
    if (laps_now > 30) laps_now = 30;
}

BUTTON void func_8003EB1C(void) {
    laps_now -= 3;
    if (laps_now < 3) laps_now = 3;
}

/* The two arcade circuits. */
BUTTON void func_8003EB68(void) {
    circuit_now = 0;
    func_8003E940();
}

BUTTON void func_8003EB98(void) {
    circuit_now = 3;
    func_8003E940();
}

/* The championship editor. */
BUTTON void func_8003EBCC(void) {
    ++race_round;
    if (race_round > rounds) race_round = rounds;
}

BUTTON void func_8003EC1C(void) {
    --race_round;
    if (race_round <= 0) race_round = 1;
}

BUTTON void func_8003EC58(void) {
    ++round_circuit[race_round];
    if (round_circuit[race_round] >= 6) round_circuit[race_round] = 0;
    championship_edited = 1;
}

BUTTON void func_8003ECD4(void) {
    --round_circuit[race_round];
    if (round_circuit[race_round] < 0) round_circuit[race_round] = 5;
    championship_edited = 1;
}

BUTTON void func_8003ED50(void) {
    round_laps[race_round] += 3;
    if (round_laps[race_round] > 30) round_laps[race_round] = 30;
    championship_edited = 1;
}

BUTTON void func_8003EDD0(void) {
    round_laps[race_round] -= 3;
    if (round_laps[race_round] < 3) round_laps[race_round] = 3;
    championship_edited = 1;
}

BUTTON void func_8003EE50(void) {
    round_pits[race_round] ^= 1;
    championship_edited = 1;
}

BUTTON void func_8003EE90(void) {
    round_reversed[race_round] ^= 1;
    championship_edited = 1;
}

static void copy_round(void) {
    round_circuit[to_round] = round_circuit[from_round];
    round_laps[to_round] = round_laps[from_round];
    round_pits[to_round] = round_pits[from_round];
    round_reversed[to_round] = round_reversed[from_round];
}

/* The add or remove button went away, so its item fades to the other state. */
static void change_edit_state(s16 state) {
    edit_state = state;
    fade = 255;
    fade_step = -8;
}

/* Adds a round after this one, on the next circuit. */
BUTTON void func_8003EED0(void) {
    to_round = rounds + 1;
    for (from_round = rounds; from_round > race_round; --from_round) {
        copy_round();
        --to_round;
    }
    ++race_round;
    round_circuit[race_round] = round_circuit[race_round - 1] + 1;
    if (round_circuit[race_round] >= 6) round_circuit[race_round] = 0;
    round_laps[race_round] = 6;
    round_pits[race_round] = 1;
    round_reversed[race_round] = 0;
    ++rounds;
    if (rounds == ROUNDS_MAX) change_edit_state(2);
    championship_edited = 1;
}

/* Removes this round. */
BUTTON void func_8003F138(void) {
    from_round = race_round + 1;
    for (to_round = race_round; to_round <= ROUNDS_MAX; ++to_round) {
        copy_round();
        ++from_round;
    }
    --rounds;
    if (race_round > rounds) --race_round;
    if (rounds == 3) change_edit_state(1);
    championship_edited = 1;
}

/* The default championship: six rounds of six laps. Boot calls it too. */
BUTTON void func_8003F304(void) {
    rounds = 6;
    championship_edited = 0;
    for (counter = 1; counter <= 6; ++counter) {
        round_circuit[counter] = default_circuit[counter];
        round_laps[counter] = 6;
        round_reversed[counter] = 0;
        round_pits[counter] = 1;
    }
    race_round = 1;
}

BUTTON void func_8003F3DC(void) { func_800383A8(viewport + SCREEN_FIRST_CAR); }

/* Back to the screen before this one. */
BUTTON void func_8003F6CC(void) {
    if (menu_depth == 0) return;
    --menu_depth;
    menu_next = menu_history[menu_depth];
    menu_history[menu_depth] = -1;
    fade_out_step = -32;
    fade_step = 0;
    fade = 0;
    D_80098594 = 255;
    D_8009859A = 0;
}

BUTTON void func_8003F778(void) { func_800383A8(5); }
BUTTON void func_8003F7A0(void) { func_800383A8(6); }
BUTTON void func_8003F7C8(void) { func_800383A8(8); }

BUTTON void func_8003F7F0(void) {
    stop_flashing();
    if (save_needed != 0) func_80050274();
    else func_800383A8(SCREEN_SAVE_PROMPT);
}

BUTTON void func_8003F8A4(void) {
    stop_flashing();
    save_needed = 1;
    func_80050274();
}

/* The pages of the records. */
BUTTON void func_8003F944(void) {
    --record_table;
    if (record_table < 0) record_table = 29;
    stop_flashing();
}

BUTTON void func_8003F9DC(void) {
    ++record_table;
    if (record_table >= 30) record_table = 0;
    stop_flashing();
}

/* Volumes, in steps of 5 percent. A step of the effect volume plays a sound. */
static void apply_music_volume(f64 percent) {
    scratch = (s16)(s32)((f64)(f32)track_volume[music_track] * ((f64)(f32)music_volume * percent));
    func_80067720(scratch);
}

BUTTON void func_8003FA78(void) {
    music_volume += 5;
    if (music_volume > 100) music_volume = 100;
    apply_music_volume(PERCENT_UP);
}

BUTTON void func_8003FB34(void) {
    music_volume -= 5;
    if (music_volume < 0) music_volume = 0;
    apply_music_volume(PERCENT_DOWN);
}

BUTTON void func_8003FBE4(void) {
    effect_volume += 5;
    if (effect_volume > 100) effect_volume = 100;
    func_80066F84(29, 1.0f, 24000, CENTER_PAN, 0);
}

BUTTON void func_8003FC50(void) {
    effect_volume -= 5;
    if (effect_volume < 0) effect_volume = 0;
    func_80066F84(29, 1.0f, 24000, CENTER_PAN, 0);
}

/* Control scheme 2 has no rumble choice. */
BUTTON void func_8003FCB0(void) {
    port_scheme[option_port] ^= 3;
    if (port_scheme[option_port] == 1) {
        item_rumble = 0;
    } else {
        item_rumble = -1;
        port_rumble[option_port] = 0;
    }
}

BUTTON void func_8003FD40(void) { port_rumble[option_port] ^= 1; }

static void show_port(void) {
    item_port_text = option_port + 37;
    item_scheme_setting = (u32)&port_scheme[option_port];
    item_rumble_setting = (u32)&port_rumble[option_port];
    item_connected = ports_connected & (1 << option_port) ? 0 : -1;
    item_rumble = port_scheme[option_port] == 1 ? 0 : -1;
}

BUTTON void func_8003FD74(void) {
    --option_port;
    if (option_port < 0) option_port = 3;
    show_port();
}

BUTTON void func_8003FE98(void) {
    ++option_port;
    if (option_port >= 4) option_port = 0;
    show_port();
}

/* Name entry: the space and rub-out keys. */
BUTTON void func_8003FFC0(void) {
    entered_name(viewport)[name_length] = ' ';
    ++name_length;
    entered_name(viewport)[name_length] = 0;
}

BUTTON void func_80040048(void) {
    if (name_length != 0) --name_length;
    entered_name(viewport)[name_length] = 0;
}

/* Continue buttons after a race. */
BUTTON void func_800414C0(void) {
    D_800A3A28 = 0;
    if (race_mode == MODE_CHAMPIONSHIP) func_800383A8(26);
    else if (player_count < 3) func_80050274();
    else func_800383A8(28);
}

static void flash_row(s16 rank) {
    record_flash[rank] = 180;
}

/* Time trial results: files the times, then shows the page if one made it. */
#define rank_one S16_AT(0x800987a0u)
#define rank_two S16_AT(0x800987e0u)
#define SHORT_CIRCUITS 5

BUTTON void func_8004177C(void) {
    D_800A3A28 = 0;
    if (circuit_now < SHORT_CIRCUITS) saved_records |= race_difficulty == 0 ? 4 : 8;
    else saved_records |= race_difficulty == 0 ? 0x10 : 0x20;
    save_needed = 1;
    if (player_count < 2) {
        rank_one = func_80040868(0);
        if (rank_one < 0) {
            func_80050274();
            return;
        }
        func_800383A8(SCREEN_RECORDS);
        record_table = race_difficulty + (circuit_now < SHORT_CIRCUITS ? 12 : 14);
        flash_row(rank_one);
        return;
    }
    /* The second player's time is not filed when the first one's made it. */
    rank_one = func_80040868(0);
    if (rank_one < 0) {
        rank_two = func_80040868(1);
        if (rank_two < 0) {
            func_80050274();
            return;
        }
    }
    func_800383A8(SCREEN_RECORDS);
    record_table = race_difficulty + (circuit_now < SHORT_CIRCUITS ? 12 : 14);
    if (rank_one >= 0) flash_row(rank_one);
    if (rank_two >= 0) flash_row(rank_two);
}

/* Championship results. An edited championship is not filed on a record page. */
BUTTON void func_800419E0(void) {
    D_800A3A28 = 0;
    saved_records |= race_difficulty == 0 ? 1 : 2;
    save_needed = 1;
    if (player_count < 2) {
        scratch = func_800401F0(0);
        if (scratch < 0 || championship_edited != 0) {
            func_80050274();
            return;
        }
        func_800383A8(SCREEN_RECORDS);
        record_table = race_difficulty + 16;
        flash_row(scratch);
        return;
    }
    rank_one = func_800401F0(0);
    if (rank_one < 0) {
        rank_two = func_800401F0(1);
        if (rank_two < 0) {
            func_80050274();
            return;
        }
    }
    if (championship_edited != 0) {
        func_80050274();
        return;
    }
    func_800383A8(SCREEN_RECORDS);
    record_table = race_difficulty + 16;
    if (rank_one >= 0) flash_row(rank_one);
    if (rank_two >= 0) flash_row(rank_two);
}

BUTTON void func_80041BB4(void) {
    D_800A3A28 = 0;
    func_800383A8(SCREEN_PLAYERS_DONE);
}

BUTTON void func_80041BE4(void) {
    D_800A3A28 = 0;
    func_80050274();
}
