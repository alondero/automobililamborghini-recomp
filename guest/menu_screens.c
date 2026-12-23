#include "menu_input.h"
#include "native_options.h"
#include "race_world.h"
/* Camera tables in race_world.h; fields of MenuState here. */
#undef target_x
#undef target_y

/* Recovered USA menu screens, runtime 0x8003816C..0x8003C184 (ROM
 * 0x38D6C..0x3CD84). The state dispatcher calls it once a frame on the game
 * thread in five of the menu and results states. It advances the menu fades
 * and draws the current screen: title, circuit and car selection, records,
 * name entry, race results, standings, statistics and the victory screen.
 * func_80042270 (guest/menu_items.c) draws and runs each screen's items.
 * Evidence and contracts: docs/menu-screens-source.md. */

/* Strings: the menu words, and a second table of result words. */
#define WORD_FORWARD 20
#define WORD_REVERSE 21
#define WORD_LAP_RECORD 22
#define WORD_RACE_RECORD 50
#define WORD_CIRCUIT_RECORDS 104
#define WORD_BEST_RACES 105         /* three pairs of tables */
#define WORD_CHAMPIONSHIP_RECORDS 108
#define driver_name(category) S32_AT(0x8013e65cu + (u32)(category) * 4u)
#define TEXT_PRESS_START S32_AT(0x8013e708u)
#define TEXT_FINAL_RANKING S32_AT(0x8013e760u)
#define TEXT_FIRST_ROUND S32_AT(0x8013e764u)
#define TEXT_AFTER_ROUNDS S32_AT(0x8013e768u)
#define TEXT_FINAL S32_AT(0x8013e76cu)
#define TEXT_STATISTICS S32_AT(0x8013e770u)
#define TEXT_ROUND S32_AT(0x8013e774u)
#define TEXT_TOTAL_TIME S32_AT(0x8013e778u)
#define TEXT_PLAYER_1 S32_AT(0x8013e77cu)
#define TEXT_PLAYER_2 S32_AT(0x8013e780u)
#define TEXT_POINTS_HEADING S32_AT(0x8013e78cu)
#define TEXT_TIME_HEADING S32_AT(0x8013e790u)
#define TEXT_VICTORY_CODE S32_AT(0x8013e7a8u)
#define TEXT_NO_CONTROLLER S32_AT(0x8013e7acu)
#define TEXT_POWER_ON S32_AT(0x8013e7b0u)
#define TEXT_COPYRIGHT ((s32)0x8008e094u)
#define TEXT_LETTERS_A ((s32)0x8008e0acu)
#define TEXT_LETTERS_J ((s32)0x8008e0c0u)
#define TEXT_LETTERS_R ((s32)0x8008e0d4u)
#define TEXT_GAP_SIGN ((s32)0x8008e0e8u)    /* "+" */
#define TEXT_STANDINGS_HEADING ((s32)0x8008e0ecu)
#define TEXT_BUFFER ((s32)0x801797e0u)
#define player_name(channel) ((s32)(0x800a4819u + (u32)((s32)(channel) * 13)))

/* Saved records. Circuit records come twice, single races then championships;
 * within each, the two directions. */
typedef struct {
    RaceTime lap[6], race[6];
    u8 lap_name[6][14], race_name[6][14];
} CircuitRecords;
_Static_assert(sizeof(CircuitRecords) == 0x108, "CircuitRecords stride");
typedef struct {
    RaceTime time[5];
    u8 name[5][14];
} BestRaces;
_Static_assert(sizeof(BestRaces) == 0x6e, "BestRaces stride");
#define circuit_records ((const CircuitRecords *)0x800a4172u)       /* 2 directions */
#define best_races ((const BestRaces *)0x800a4382u)                 /* 3 x 2 */
#define championship_records ((const CircuitRecords *)0x800a4616u)  /* 2 directions */
#define RECORD_PAGES 30

/* Results of the last race or championship. */
#define finish_gaps ((const RaceTime *)0x80098e98u)     /* by place */
#define NO_FINISH 60                                    /* minutes of a car without a time */
#define PAID_PLACES 6

/* Car models shown by the car and victory screens. */
typedef struct {
    s16 more, field_02;
    u32 mesh;
    s16 field_08, field_0a, field_0c, field_0e, field_10, field_12, field_14, field_16, field_18;
    u8 unknown_1a[6];
} ModelPart;
_Static_assert(sizeof(ModelPart) == 0x20, "ModelPart stride");
typedef struct {
    u8 unknown_00[8];
    const ModelPart *wheels;
    u8 unknown_0c[4];
    u32 texture;
    u32 shadow_mesh;
} CarModel;
_Static_assert(sizeof(CarModel) == 0x18, "CarModel stride");
#define car_models ((const CarModel *)0x8013d490u)
#define FULL_TURN (360 * 64)

#define PAD_START 0x1000
#define circuit_angle F32_AT(0x800985d4u)
#define demo_circuit S16_AT(0x800ce774u)

/* Display lists. */
#define LIST_FILL_BLACK 0x801f90e0u
#define LIST_MODEL 0x8011f2a0u

/* The original keeps two limits of 360 for every screen that turns a circuit. */
#define TURN_CIRCUIT 0x8008e188u
#define TURN_CIRCUIT_WIDE 0x8008e198u
#define TURN_CIRCUIT_MID 0x8008e1a8u
#define TURN_ALL_CIRCUITS 0x8008e1b8u
#define TURN_CHAMPIONSHIP 0x8008e1c8u
#define TURN_RECORDS 0x8008e1e0u
#define CAR_DISTANCE F64_AT(0x8008e1d8u)                /* -500 */

extern const u8 menu_options_logo[];
void func_80038110(void);           /* menu lighting for the save screens */
void func_8004384C(void);           /* 3D view setup */
void func_800454DC(const void *image, s32 x, s32 y, s32 unknown_3, s32 unknown_4, s32 width, s32 height,
                   s32 alpha);
void func_800486D8(void);           /* panel frame and title */
void func_80049024(s32 left, s32 top, s32 right, s32 bottom);   /* plain area of the panel */
void func_80049894(s32 left, s32 top, s32 right, s32 bottom);   /* sunken area */
void func_80044E2C(s32 circuit, s32 x, s32 y, f32 scale, f32 heading);  /* circuit in 3D */
void func_8005464C(s16 minutes, s16 seconds, s16 fraction);     /* time into text_buffer */
void func_80041C14(s32 player, s32 x, s32 y);                   /* one player's result */
void func_80041E04(s32 minutes, s32 seconds, s32 fraction, s32 x, s32 y);   /* victory code */
void func_8004DDE8(void);           /* save device screens */
void func_8004FBDC(void);           /* look for a save device */
void func_8000A6C0(s16 object);

static void emit(u32 w0, u32 w1) {
    MenuGfx *const command = (MenuGfx *)display_list_cursor;
    display_list_cursor = (u32)(command + 1);
    command->w0 = w0;
    command->w1 = w1;
}
static void draw_list(u32 list) { emit(0x06000000u, list); }

static void draw_logo(s32 alpha) { func_800454DC(menu_options_logo, 36, 20, 64, 16, 256, 48, alpha); }
static void draw_time(const RaceTime *time) {
    func_8005464C(time->field[1], time->field[2], time->field[3]);
}
static void write_digit(s32 value) {
    text_buffer[0] = (u8)(value + '0');
    text_buffer[1] = 0;
}
static void copy_text(const char *text) {
    u8 *out = text_buffer;
    while ((*out++ = (u8)*text++) != 0) {}
}

/* The panel has stopped moving and shows its final screen. */
static s32 settled(void) {
    return menu_state.screen == menu_state.next_screen && menu_state.transition >= 201;
}

static void turn_circuit(u32 limits) {
    circuit_angle = circuit_angle + 1.0f;
    if (F64_AT(limits) < (f64)circuit_angle)
        circuit_angle = (f32)((f64)circuit_angle - F64_AT(limits + 8));
}

static void animate_fades(void) {
    if (menu_state.highlight_delta != 0) {
        menu_state.highlight += menu_state.highlight_delta;
        if (menu_state.highlight >= 256) {
            menu_state.highlight = 255;
            menu_state.highlight_delta = -menu_state.highlight_delta;
        } else if (menu_state.highlight < 17) {
            menu_state.highlight = 16;
            menu_state.highlight_delta = -menu_state.highlight_delta;
        }
    }
    if (menu_state.screen_delta != 0) {
        menu_state.transition += menu_state.screen_delta;
        if (menu_state.transition >= 256) {
            menu_state.transition = 255;
            menu_state.screen_delta = 0;
        } else if (menu_state.transition < 0) {
            menu_state.screen_delta = 0;
            menu_state.transition = 0;
        }
    }
    if (menu_state.logo_delta != 0) {
        menu_state.logo += menu_state.logo_delta;
        if (menu_state.logo >= 256) {
            menu_state.logo = 256;
            menu_state.logo_delta = 0;
        } else if (menu_state.logo < 0) {
            menu_state.logo_delta = 0;
            menu_state.logo = 0;
        }
    }
}

static void start_demo(void) {
    if (++demo_circuit >= 6) demo_circuit = 0;
    race_circuit = demo_circuit;
    lap_count = 1;
    player_count = 1;
    race_difficulty = 1;
    S16_AT(0x800ce770u) = 1;
    race_round = 0;
    race_mode = MODE_DEMO;
    if (++demo_scene >= 20) demo_scene = 0;
    game_state = 7;
    demo_timer = 1500;
    S16_AT(0x800ce782u) = 270;
}

/* START on any connected controller opens the menu, by way of the save
 * device screen when one needs attention. */
static void read_title_input(void) {
    if (fade_level != 255 || !(connected_ports & 1)) return;
    for (counter = 0; counter < 4; ++counter) {
        if (!(connected_ports & (1 << counter)) || !(pressed_buttons(counter) & PAD_START)) continue;
        consumed_buttons(counter) |= PAD_START;
        pressed_buttons(counter) &= (u16)~PAD_START;
        if (menu_port < 0) {
            menu_state.port = counter;
            menu_port = menu_state.port;
        }
        func_8004FBDC();
        if (save_possible != 0 && save_file_exists != 0 && records_settled == 0) {
            save_prompt = 5;
            menu_state.next_screen = 30;
        } else {
            menu_state.next_screen = 1;
        }
        func_8003CD84();
        if (save_prompt == 5 || save_prompt == 6) menu_state.next_item = 1;
    }
}

static void title_screen(void) {
    draw_logo(256);
    if (control_scheme(0) != 0) {
        draw_large_text(TEXT_PRESS_START, 160, 200, 1.0f, 255);
        draw_list(LIST_SMALL_FONT);
    } else {
        draw_list(LIST_SMALL_FONT);
        draw_small_text(TEXT_NO_CONTROLLER, 160, 190, 1);
        draw_small_text(TEXT_POWER_ON, 160, 200, 1);
    }
    draw_list(LIST_SMALL_FONT);
    draw_small_text(TEXT_COPYRIGHT, 160, 68, 1);

    --menu_state.title_timer;
    if (menu_state.title_timer > 0) {
        read_title_input();
        return;
    }
    if (menu_state.title_timer == 0) {
        fade_level = 255;
        fade_step = -24;
        fade_delay = 0;
    } else {
        menu_state.title_timer = -1;
    }
    if (fade_level == 0) start_demo();
}

/* A panel with nothing but the item list. */
static void item_screen(s32 left, s32 right, s32 bottom) {
    func_800486D8();
    func_80049024(left, 30, right, bottom);
    func_80042270();
}

static void circuit_screen(s32 y, s32 window_bottom, s32 panel_top, u32 limits) {
    func_800486D8();
    func_80044E2C(chosen_circuit[0], 160, y, 0.7f, circuit_angle);
    func_80049894(6, 30, -6, window_bottom);
    func_80049024(6, panel_top, -6, -5);
    func_80042270();
    turn_circuit(limits);
}

static void all_circuits_screen(void) {
    func_800486D8();
    func_80044E2C(0, 112, 120, 0.45f, circuit_angle);
    func_80044E2C(1, 72, 95, 0.425f, circuit_angle + 30.0f);
    func_80044E2C(2, 120, 80, 0.4f, circuit_angle + 60.0f);
    func_80049894(6, 30, -139, -39);
    func_80049024(6, 130, -139, -6);
    func_80044E2C(3, 208, 120, 0.45f, circuit_angle);
    func_80044E2C(4, 248, 95, 0.425f, circuit_angle + 30.0f);
    func_80044E2C(5, 200, 80, 0.4f, circuit_angle + 60.0f);
    func_80049894(139, 30, -6, -39);
    func_80049024(139, 130, -6, -6);
    func_80042270();
    turn_circuit(TURN_ALL_CIRCUITS);
}

/* The item list of this screen shows the round being edited, so its value
 * pointers and two arrows are rewritten each frame. */
static void championship_screen(void) {
    func_800486D8();
    func_80049024(6, 80, -71, -5);
    func_80049024(202, 80, -6, -5);
    func_80044E2C(chosen_circuit[race_round], 108, 56, 0.45f, circuit_angle);
    func_80049894(6, 30, -113, -134);
    func_80049024(161, 30, -6, -135);
    func_80042270();
    S16_AT(0x801eae62u) = championship_rounds == 12 ? -1 : 0;
    S16_AT(0x801eae82u) = championship_rounds == 3 ? -1 : 0;
    U32_AT(0x801eafc8u) = 0x800ce6e0u + (u32)(race_round * 2);
    U32_AT(0x801eb028u) = 0x800ce720u + (u32)(race_round * 2);
    U32_AT(0x801eb048u) = 0x800ce720u + (u32)(race_round * 2);
    U32_AT(0x801eb068u) = 0x800ce700u + (u32)(race_round * 2);
    U32_AT(0x801eb088u) = 0x800ce700u + (u32)(race_round * 2);
    turn_circuit(TURN_CHAMPIONSHIP);
}

/* Shows the model in row on the two scene objects of the menu. */
static void show_car(void) {
    vehicles[static_tail].model = car_models[row].texture;
    part_index = (s16)vehicles[vehicles[moving_tail].previous_object].first_part;
    parts[part_index].flags = 0;
    parts[part_index].mesh = car_models[row].shadow_mesh;
    part_index = (s16)vehicles[static_tail].first_part;
}

/* Clears the panel's upper area for a 3D model. */
static void begin_model(s32 bottom) {
    draw_list(LIST_FILL_BLACK);
    emit(0xf6000000u | ((u32)(menu_state.shown_right - 11) & 0x3ff) << 14
             | ((u32)(menu_state.shown_bottom - bottom) & 0x3ff) << 2,
         ((u32)(menu_state.shown_left + 9) & 0x3ff) << 14 | ((u32)(menu_state.shown_top + 32) & 0x3ff) << 2);
    draw_list(LIST_MODEL);
    now_channel = 1;
}

static void car_screen(void) {
    func_800486D8();
    func_80049894(6, 30, -6, -68);
    func_80049024(6, 126, -6, -6);
    func_80042270();
    if (menu_state.screen_delta >= 0) {
        row = model_of_player[viewport];
        show_car();
        for (counter = 0; counter < WHEELS; ++counter) {
            const ModelPart *source = &car_models[row].wheels[counter];
            Part *part = &parts[part_index];
            part->mesh = source->mesh;
            part->field_0e = source->field_08;
            part->field_10 = source->field_0a;
            part->field_12 = source->field_0c;
            part->field_14 = source->field_0e;
            part->steer_angle = source->field_10;
            part->roll_angle = source->field_12;
            part->offset_x = source->field_14;
            part->height = (s16)(source->field_16 - 5);
            part->offset_z = source->field_18;
            part_index = part->next_part;
        }
    }
    vehicles[static_tail].rotation_y += 64;
    if (vehicles[static_tail].rotation_y > FULL_TURN) vehicles[static_tail].rotation_y -= FULL_TURN;
    vehicles[moving_tail].rotation_y = vehicles[static_tail].rotation_y;
    reach = (f32)(200 - menu_state.transition);     /* the car drives in with the panel */
    if (reach < 0.0f) reach = 0.0f;
    vehicles[static_tail].position_z = (f32)(CAR_DISTANCE - (f64)(reach * 50.0f));
    begin_model(72);
    func_8000A6C0(static_tail);
    func_8000A6C0(moving_tail);
}

static void record_title(s32 word, s32 reversed) {
    draw_chrome_text((s32)menu_words[word], 160, 55, 1);
    draw_chrome_text((s32)menu_words[reversed ? WORD_REVERSE : WORD_FORWARD], 160, 72, 1);
    draw_list(LIST_SMALL_FONT);
}

static void record_line(s32 word, const u8 *name, const RaceTime *time, s32 y) {
    draw_small_text((s32)menu_words[word], 160, y - 15, 1);
    draw_small_text((s32)name, 150, y, 0);
    draw_time(time);
    draw_small_text(TEXT_BUFFER, 100, y, 1);
}

static void circuit_record_page(s32 word, s32 circuit, s32 reversed, const CircuitRecords *records) {
    func_80044E2C(circuit, 160, 110, 0.85f, circuit_angle);
    record_title(word, reversed);
    record_line(WORD_LAP_RECORD, records[reversed].lap_name[circuit], &records[reversed].lap[circuit], 115);
    record_line(WORD_RACE_RECORD, records[reversed].race_name[circuit], &records[reversed].race[circuit], 155);
}

static void best_races_page(s32 table) {
    const BestRaces *best = &best_races[table];
    record_title(WORD_BEST_RACES + (table >> 1), table & 1);
    hits = 96;
    for (counter = 0; counter < 5; ++counter) {
        text_buffer[0] = (u8)(counter + '1');
        text_buffer[1] = ':';
        text_buffer[2] = 0;
        draw_small_text(TEXT_BUFFER, 55, hits, 1);
        if (record_blink[counter] == 0 || !(game_tick & 0x10)) {
            draw_small_text((s32)best->name[counter], 150, hits, 0);
            draw_time(&best->time[counter]);
            draw_small_text(TEXT_BUFFER, 100, hits, 1);
        }
        hits += 17;
    }
}

static void records_screen(void) {
    if (menu_state.logo != 0) draw_logo(menu_state.logo);
    func_800486D8();
    func_80049894(6, 30, -6, -40);
    func_80049024(6, 164, -6, -6);
    func_80042270();
    turn_circuit(TURN_RECORDS);
    if (!settled()) return;
    for (counter = 0; counter < 5; ++counter)
        if (record_blink[counter] != 0) --record_blink[counter];
    const s32 page = (u16)record_page;
    if (page < 12) circuit_record_page(WORD_CIRCUIT_RECORDS, page >> 1, page & 1, circuit_records);
    else if (page < 18) best_races_page(page - 12);
    else if (page < RECORD_PAGES)
        circuit_record_page(WORD_CHAMPIONSHIP_RECORDS, (page - 18) >> 1, page & 1, championship_records);
}

/* The letter under the cursor in one row: every second glyph is a space. */
static void find_letter(s32 glyphs, s32 letter, s32 y) {
    for (counter = 0; counter < glyphs; counter += 2) {
        if (!(glyph_left[counter] - 5 < menu_state.cursor_x && menu_state.cursor_x < glyph_left[counter] + 21))
            continue;
        menu_state.character = (s16)((counter >> 1) + letter);
        menu_state.target_x = (s16)((glyph_width[menu_state.character] >> 1) + glyph_left[counter] + 2);
        menu_state.target_y = (s16)y;
        return;
    }
}

static void name_screen(void) {
    func_800486D8();
    func_80049894(6, 30, -6, -126);
    func_80049894(6, 62, -6, -40);
    func_80049024(6, 148, -6, -6);
    func_80042270();
    if (menu_state.name_length < 13) {
        S16_AT(0x801eb162u) = 0;
    } else {
        /* A full name: disable typing and move to the next item. */
        S16_AT(0x801eb162u) = -1;
        if (menu_state.next_item == 1) {
            menu_state.next_item = 2;
            menu_state.highlight = 255;
            menu_state.highlight_delta = -8;
        }
    }
    if (!settled()) return;
    draw_chrome_text(TEXT_LETTERS_A, 160, 103, 1);
    if (menu_state.cursor_y < 124) find_letter(17, 'A', 110);
    draw_chrome_text(TEXT_LETTERS_J, 160, 128, 1);
    if (menu_state.cursor_y >= 124 && menu_state.cursor_y < 149) find_letter(15, 'J', 135);
    draw_chrome_text(TEXT_LETTERS_R, 160, 153, 1);
    if (menu_state.cursor_y >= 150) find_letter(17, 'R', 160);
    draw_chrome_text(player_name(viewport), 160, 70, 1);
}

/* Result tables. A race of more than six cars uses closer rows, and one of
 * more than eight uses two columns of eight with shortened names. */
#define wide_rows() (field_size > 6)
#define two_columns() (field_size > 8)
enum { COLUMN_PLACE = 60, COLUMN_NAME = 76, COLUMN_POINTS = 148 };

static void table_heading(s32 text, s32 x) {
    if (two_columns()) {
        copy_text("POS NAME    P POS NAME    P");
        text = TEXT_BUFFER;
        x = 48;
    }
    draw_small_text(text, x, 80, 0);
}

/* viewport_port is the row's place; hits its authored height. */
static void table_text(s32 text, s32 x, s32 column, s32 centered) {
    s32 y = hits;
    if (wide_rows()) y = 94 + ((viewport_port - 1) & 7) * 11;
    if (two_columns()) x = column + (viewport_port > 8 ? 112 : 0);
    draw_small_text(text, x, y, centered);
}

static void table_place(void) {
    hits = (s16)(viewport_port * 12 + 88);
    if (viewport_port < 10) {
        write_digit(viewport_port);
    } else {
        text_buffer[0] = '1';
        text_buffer[1] = (u8)(viewport_port - 10 + '0');
        text_buffer[2] = 0;
    }
    table_text(TEXT_BUFFER, 68, COLUMN_PLACE, 1);
}

static void table_player_name(s32 x) {
    s32 name = player_name(now_channel);
    if (two_columns()) {
        const u8 *in = (const u8 *)name;
        s32 i = 0;
        for (; i < 7 && in[i] != 0; ++i) text_buffer[i] = in[i];
        text_buffer[i] = 0;
        name = TEXT_BUFFER;
    }
    table_text(name, x, COLUMN_NAME, 0);
}

static void table_driver_name(s32 x) {
    s32 name = driver_name(vehicles[scratch_vehicle].category);
    if (two_columns()) {
        const s32 number = now_channel - 1;
        u8 *out = text_buffer + 4;
        copy_text("CPU ");
        if (number >= 10) *out++ = '1';
        *out++ = (u8)(number % 10 + '0');
        *out = 0;
        name = TEXT_BUFFER;
    }
    table_text(name, x, COLUMN_NAME, 0);
}

static void table_name(s32 x) {
    scratch_vehicle = vehicle_of_channel[now_channel];
    if (vehicles[scratch_vehicle].channel < FIRST_COMPUTER_CHANNEL) table_player_name(x);
    else table_driver_name(x);
}

static void results_screen(void) {
    func_800486D8();
    func_80049894(6, 30, -6, -41);
    func_80049024(6, 168, -6, -6);
    func_80042270();
    if (!settled()) return;
    draw_chrome_text(TEXT_FINAL_RANKING, 160, 56, 1);
    draw_list(LIST_SMALL_FONT);
    if (player_count < 3) table_heading(TEXT_POINTS_HEADING, 58);
    else draw_small_text(TEXT_TIME_HEADING, 58, 80, 0);
    for (viewport_port = 1; viewport_port <= field_size; ++viewport_port) {
        table_place();
        if (player_count < 3) {
            write_digit(viewport_port <= PAID_PLACES ? points_of_place[viewport_port] : 0);
            table_text(TEXT_BUFFER, 252, COLUMN_POINTS, 1);
        } else {
            if (viewport_port >= 2 && finish_gaps[viewport_port].field[1] < NO_FINISH)
                draw_small_text(TEXT_GAP_SIGN, 200, hits, 1);
            draw_time(&finish_gaps[viewport_port]);
            draw_small_text(TEXT_BUFFER, 235, hits, 1);
        }
        for (now_channel = 1; now_channel <= field_size; ++now_channel)
            if (racers[now_channel].place == viewport_port) break;
        scratch = player_count < 3 ? 100 : 80;
        table_name(scratch);
    }
}

static void standings_title(void) {
    if (championship_rounds < race_round) {
        draw_chrome_text(TEXT_FINAL, 160, 56, 1);
    } else if (race_round == 1) {
        draw_chrome_text(TEXT_FIRST_ROUND, 160, 56, 1);
    } else {
        write_number(race_round, 2, 1);
        draw_chrome_text(TEXT_BUFFER, 150, 56, 1);
        draw_chrome_text(TEXT_AFTER_ROUNDS, 160, 56, 1);
    }
}

static void standings_screen(void) {
    func_800486D8();
    func_80049894(6, 30, -6, -41);
    func_80049024(6, 168, -6, -6);
    func_80042270();
    if (!settled()) return;
    standings_title();
    draw_list(LIST_SMALL_FONT);
    table_heading(TEXT_STANDINGS_HEADING, 56);
    for (viewport_port = 1; viewport_port <= field_size; ++viewport_port) {
        table_place();
        for (now_channel = 1; now_channel <= field_size; ++now_channel)
            if (standing_place[now_channel] == viewport_port) break;
        write_number(standing_points[now_channel], 3, 1);
        table_text(TEXT_BUFFER, 252, COLUMN_POINTS, 1);
        table_name(100);
    }
}

static void round_time_table(s32 player, s32 top, s32 total_y) {
    for (viewport_port = 0; viewport_port < 3; ++viewport_port) {
        hits = (s16)(viewport_port * 12 + top);
        draw_small_text(TEXT_ROUND, 75, hits, 0);
        write_digit(viewport_port + 1);
        draw_small_text(TEXT_BUFFER, 125, hits, 0);
        draw_time(round_time(player, viewport_port));
        draw_small_text(TEXT_BUFFER, 175, hits, 0);
    }
    draw_small_text(TEXT_TOTAL_TIME, 75, total_y, 0);
    draw_time(&total_times[player]);
    draw_small_text(TEXT_BUFFER, 175, total_y, 0);
}

static void statistics_screen(void) {
    func_800486D8();
    func_80049894(6, 30, -6, -41);
    func_80049024(6, 168, -6, -6);
    func_80042270();
    if (!settled()) return;
    if (player_count == 1) {
        draw_chrome_text(TEXT_STATISTICS, 160, 56, 1);
        draw_list(LIST_SMALL_FONT);
        round_time_table(0, 96, 148);
        return;
    }
    draw_list(LIST_SMALL_FONT);
    draw_small_text(TEXT_PLAYER_1, 160, 50, 1);
    round_time_table(0, 60, 100);
    draw_small_text(TEXT_PLAYER_2, 160, 120, 1);
    round_time_table(1, 130, 170);
}

static void split_results_screen(void) {
    func_800486D8();
    func_80049894(6, 30, -120, -109);
    func_80049894(120, 30, -6, -109);
    func_80049894(6, 98, -120, -41);
    func_80049894(120, 98, -6, -41);
    func_80049024(6, 168, -6, -6);
    if (settled()) {
        draw_list(LIST_SMALL_FONT);
        func_80041C14(0, 100, 52);
        func_80041C14(1, 216, 52);
        func_80041C14(2, 100, 120);
        if (player_count == 4) func_80041C14(3, 216, 120);
    }
    func_80042270();
}

/* The winner's car, total time and, for the first three models on the expert
 * level, a victory code. */
static void victory_content(void) {
    draw_chrome_text(player_name(victory_player), 160, 50, 1);
    begin_model(42);
    row = model_of_player[victory_player];
    show_car();
    parts[part_index].steer_angle = 105;
    part_index = parts[part_index].next_part;
    parts[part_index].steer_angle = 285;
    if (game_tick & 1) {
        second_index = vehicles[static_tail].linked_object;
        vehicles[second_index].texture_u += 2;
        vehicles[second_index].texture_v += 1;
    }
    func_8000A6C0(static_tail);
    func_8000A6C0(moving_tail);
    draw_list(LIST_SMALL_FONT);
    draw_small_text(TEXT_TOTAL_TIME, 124, 155, 1);
    row = (s16)(victory_player - 1);
    draw_time(&total_times[row]);
    draw_small_text(TEXT_BUFFER, 204, 155, 1);
    if (race_difficulty == 0 || model_of_player[victory_player] >= 3 || saved_result != 0) return;
    draw_small_text(TEXT_VICTORY_CODE, 98, 170, 1);
    func_80041E04(total_times[row].field[1], total_times[row].field[2], total_times[row].field[3], 172, 170);
}

static void victory_screen(void) {
    func_800486D8();
    func_80049894(6, 30, -6, -40);
    func_80049024(6, 172, -6, -6);
    if (settled()) victory_content();
    func_80042270();
}

__attribute__((section(".recomp_patch")))
void func_80038D6C(void) {
    if (menu_state.screen >= 18 && menu_state.screen < 21) func_80038110();
    else func_8004384C();
    animate_fades();
    if (native_options_frame()) return;
    switch (menu_state.screen) {
    case 1:
        draw_logo(256);
        item_screen(8, -8, -6);
        break;
    case 2:
        if (menu_state.logo != 0) draw_logo(menu_state.logo);
        item_screen(8, -8, -6);
        break;
    case 3:
        circuit_screen(90, -64, 113, TURN_CIRCUIT);
        break;
    case NATIVE_SCREEN_OPTIONS: case 5: case 6:
        draw_logo(256);
        item_screen(6, -6, -6);
        break;
    case 7:
        records_screen();
        break;
    case 8:
        draw_logo(256);
        item_screen(6, -6, -4);
        break;
    case 9:
        circuit_screen(65, -112, 103, TURN_CIRCUIT_WIDE);
        break;
    case 10:
        championship_screen();
        break;
    case 11:
        all_circuits_screen();
        break;
    case 12:
        circuit_screen(80, -88, 101, TURN_CIRCUIT_MID);
        break;
    case 13: case 14: case 15: case 16: case 17:
        car_screen();
        break;
    case 18: case 19: case 20: case 30: case 31:
        func_8004DDE8();
        break;
    case 21: case 22: case 23: case 24:
        name_screen();
        break;
    case 25:
        results_screen();
        break;
    case 26:
        standings_screen();
        break;
    case 27:
        statistics_screen();
        break;
    case 28:
        split_results_screen();
        break;
    case 29:
        victory_screen();
        break;
    default:
        title_screen();
        break;
    }
}
