#include "native_options.h"
#include "option_ids.h"

#ifndef LAMBO_GUEST_VANILLA
/* Port settings on the game's own OPTIONS screens. This file only lays out the
 * ROM's item records and calls the ROM's panel, plate, arrow and font routines.
 * The host owns every value; see docs/native-options-menu.md.
 *
 * Guest patch data is not in a save state. Nothing here may hold state: every
 * record below is rebuilt from the host and menu_state before each use. */
extern void draw_picture_in_pieces(const void *image, s32 x, s32 y, s32 unknown_3,
                          s32 unknown_4, s32 width, s32 height, s32 unknown_7);
extern void draw_menu_panel(void); /* panel frame and title */
extern void draw_plain_area(s32 left, s32 top, s32 right, s32 bottom);
extern const u8 menu_options_logo[];

/* ROM words this menu reuses. */
enum { WORD_CONTROLLERS = 36, WORD_DONE = 29, WORD_GAME = 30, WORD_SOUND = 31,
       WORD_DIFFICULTY = 19, WORD_NOVICE = 20, WORD_EXPERT = 21,
       WORD_BASIC_SERIES = 61, WORD_PRO_SERIES = 62, WORD_RACE_AGAIN = 69 };
enum { SCREEN_RESULTS = 25 };
/* Item words at and above this index name an entry of texts[]. */
enum { PORT_WORD = 0x400 };
/* Guest rows use item_options values below -1; the host owns 0 and above. */
enum { ITEM_SERIES = -2, ITEM_DIFFICULTY = -3 };
#define ROM_CALLBACK(address) ((void (*)(void))(address))
/* The menu calls a button by its address in the ROM: the names in
 * guest/function_names.h stand for 0xc00 more. */
#define ROM_DONE ROM_CALLBACK(0x8003eacc)
#define ROM_GAME_OPTIONS ROM_CALLBACK(0x8003eb78)   /* open_game_options_button */
#define ROM_SOUND ROM_CALLBACK(0x8003eba0)          /* open_sound_options_button */
#define ROM_CONTROLLERS ROM_CALLBACK(0x8003ebc8)    /* open_controller_options_button */
#define ROM_CONTINUE ROM_CALLBACK(0x800408c0)       /* continue_after_race_button */
#define ROM_TOGGLE_SETTING ROM_CALLBACK(0x8003da98) /* toggle_setting_button */

enum { ROW_CHOICE, ROW_NUMBER, ROW_SIGNED, ROW_SERIES, ROW_DIFFICULTY };
typedef struct {
    const char *label;
    s16 option, style;
    const char *const *choices;
} Row;
/* The most rows that fit above DONE. It also sizes the scratch below. */
enum { PAGE_ROWS = 5, PAGE_ITEMS = 1 + PAGE_ROWS * 4 + 1 };
typedef struct {
    const char *title;
    Row rows[PAGE_ROWS];
    const char *action_label;
    void (*action)(void);
} Page;
void toggle_setting_button(void);
static void step_series(void);
static void start_arcade_race(void);

static const char *const off_on[] = {"OFF", "ON"};
static const char *const split_fog[] = {"ORIGINAL", "CLEAR"};
static const char *const window_modes[] = {"WINDOWED", "FULLSCREEN"};
#define SIZE_TEXT(width, height) #width "X" #height,
static const char *const window_sizes[] = {LAMBO_WINDOW_SIZES(SIZE_TEXT) "CUSTOM"};
#undef SIZE_TEXT
static const char *const aspect_ratios[] = {"ORIGINAL", "EXPAND"};
static const char *const hud_positions[] = {"ORIGINAL", "16:9", "EXPAND"};
static const char *const resolutions[] = {"ORIGINAL", "ORIGINAL 2X", "AUTO"};
static const char *const samples[] = {"OFF", "2X", "3X", "4X"};
static const char *const antialiasing[] = {"OFF", "2X", "4X", "8X"};
static const char *const frame_rates[] = {"ORIGINAL", "DISPLAY", "MANUAL"};
static const char *const track_details[] = {"ORIGINAL", "ENHANCED", "MAXIMUM", "CUSTOM"};
static const char *const draw_distances[] = {"ORIGINAL", "FAR", "VERY FAR", "UNLIMITED", "CUSTOM"};
static const char *const weathers[] = {"ORIGINAL", "SUNSET", "NIGHT", "WET", "WET NIGHT", "CHANGING"};
static const char *const arcade_time_bonuses[] = {"ORIGINAL", "+2 SEC", "+4 SEC"};

/* Values index these lists directly. The host checks the same counts against
 * the enums it returns, so a new enum value fails the build. */
#define CHECK_CHOICES(list, count) \
    _Static_assert(sizeof(list) / sizeof((list)[0]) == (count), #list " length")
CHECK_CHOICES(window_modes, WINDOW_MODE_CHOICES);
CHECK_CHOICES(window_sizes, WINDOW_SIZE_CUSTOM + 1);
CHECK_CHOICES(hud_positions, HUD_POSITION_CHOICES);
CHECK_CHOICES(resolutions, RESOLUTION_CHOICES);
CHECK_CHOICES(antialiasing, ANTIALIASING_CHOICES);
CHECK_CHOICES(frame_rates, FRAME_RATE_CHOICES);
CHECK_CHOICES(track_details, TRACK_DETAIL_CUSTOM + 1);
CHECK_CHOICES(draw_distances, DRAW_DISTANCE_CUSTOM + 1);
CHECK_CHOICES(arcade_time_bonuses, ARCADE_TIME_BONUS_CHOICES);
CHECK_CHOICES(weathers, WEATHER_CHOICES);

static const Page pages[NATIVE_SCREEN_COUNT] = {
    {"[[[[DISPLAY[[[[", {
        {"WINDOW MODE", OPTION_WINDOW_MODE, ROW_CHOICE, window_modes},
        {"WINDOW SIZE", OPTION_WINDOW_SIZE, ROW_CHOICE, window_sizes},
        {"ASPECT RATIO", OPTION_ASPECT_RATIO, ROW_CHOICE, aspect_ratios},
        {"HUD POSITION", OPTION_HUD_POSITION, ROW_CHOICE, hud_positions},
        {"HDR", OPTION_HDR, ROW_CHOICE, off_on}}, 0, 0},
    {"[[[GRAPHICS[[[", {
        {"RESOLUTION", OPTION_RESOLUTION, ROW_CHOICE, resolutions},
        {"SUPERSAMPLE", OPTION_SUPERSAMPLING, ROW_CHOICE, samples},
        {"ANTI-ALIASING", OPTION_ANTIALIASING, ROW_CHOICE, antialiasing},
        {"FRAME RATE", OPTION_FRAME_RATE, ROW_CHOICE, frame_rates},
        {"FRAME LIMIT", OPTION_FRAME_LIMIT, ROW_NUMBER, 0}}, 0, 0},
    {"[[[[SCENERY[[[[", {
        {"TRACK DETAIL", OPTION_TRACK_DETAIL, ROW_CHOICE, track_details},
        {"DRAW DISTANCE", OPTION_DRAW_DISTANCE, ROW_CHOICE, draw_distances},
        {"FOG", OPTION_FOG, ROW_NUMBER, 0},
        {"3-4P FOG", OPTION_SPLIT_FOG, ROW_CHOICE, split_fog},
        {"3-4P SKY", OPTION_SPLIT_SKY, ROW_CHOICE, off_on}}, 0, 0},
    {"[[[[[VIEW[[[[[", {
        {"DISTANCE", OPTION_CAMERA_DISTANCE, ROW_NUMBER, 0},
        {"HEIGHT", OPTION_CAMERA_HEIGHT, ROW_NUMBER, 0},
        {"WIDE ANGLE", OPTION_FIELD_OF_VIEW, ROW_SIGNED, 0},
        {"CAR DETAILS", OPTION_CAR_DETAILS, ROW_CHOICE, off_on},
        {"BLUE HUD BAR", OPTION_BLUE_HUD_BAR, ROW_CHOICE, off_on}}, 0, 0},
    {"[[[GAMEPLAY[[[", {
        {"CARS PER RACE", OPTION_RACE_CARS, ROW_NUMBER, 0},
        {"AUTO PITS", OPTION_AUTO_PIT_STOPS, ROW_CHOICE, off_on},
        {"SLIP RUMBLE", OPTION_SLIP_RUMBLE, ROW_CHOICE, off_on},
        {"MENU STICK", OPTION_MENU_STICK, ROW_NUMBER, 0},
        {"TYRE DISPLAY", OPTION_TIRE_DISPLAY, ROW_CHOICE, off_on}}, 0, 0},
    {"[ARCADE SETUP[", {
        {"SERIES", -1, ROW_SERIES, 0},
        {"DIFFICULTY", -1, ROW_DIFFICULTY, 0},
        {"TIME BONUS", OPTION_ARCADE_TIME_BONUS, ROW_CHOICE, arcade_time_bonuses},
        {"WEATHER", OPTION_WEATHER, ROW_CHOICE, weathers}},
     "START RACE", start_arcade_race},
};

/* Scratch for one screen: DONE, each row's two to four items, a terminator.
 * Kept in .data because the patch image must have no .bss. */
#define SCRATCH __attribute__((section(".data")))
static SCRATCH MenuItem items[PAGE_ITEMS];
static SCRATCH s16 item_options[PAGE_ITEMS];
static SCRATCH const char *texts[PAGE_ROWS * 2];
static SCRATCH char numbers[PAGE_ROWS][8];
static SCRATCH s16 item_count, text_count, word_borrowed;
static SCRATCH const char *spare_word;

static MenuItem *add_item(s32 kind, s32 x, s32 y, void (*activate)(void), s32 option) {
    MenuItem *item = &items[item_count];
    item_options[item_count++] = option;
    item->kind = kind;
    item->availability = 0;
    item->activate = activate;
    item->value = 0;
    item->x = x;
    item->y = y;
    for (s32 i = 0; i < 4; ++i) item->neighbor[i] = -1;
    item->label = 0;
    for (s32 i = 0; i < 3; ++i) item->choice[i] = 0;
    return item;
}

static s16 add_text(const char *text) {
    texts[text_count] = text;
    return PORT_WORD + text_count++;
}

static MenuItem *add_plate(const char *text, s32 x, s32 y) {
    MenuItem *item = add_item(MENU_ITEM_TEXT, x, y, 0, -1);
    item->choice[0] = add_text(text);
    return item;
}

static const char *format_number(char *out, s32 value, s32 style) {
    char *cursor = out;
    u32 magnitude = value < 0 ? -(u32)value : (u32)value;
    if (magnitude > 9999) magnitude = 9999;
    if (value < 0) *cursor++ = '-';
    else if (style == ROW_SIGNED && value > 0) *cursor++ = '+';
    u32 unit = 1;
    while (magnitude / unit >= 10) unit *= 10;
    for (; unit; unit /= 10) *cursor++ = (char)('0' + magnitude / unit % 10);
    *cursor = 0;
    return out;
}

static void step_row(void) {
    lambo_option_step(item_options[menu_state.item],
                      menu_state.items[menu_state.item].kind == MENU_ITEM_LEFT ? -1 : 1);
}

static void open_display(void) { change_screen(NATIVE_SCREEN_FIRST); }
static void open_graphics(void) { change_screen(NATIVE_SCREEN_FIRST + 1); }
static void open_scenery(void) { change_screen(NATIVE_SCREEN_FIRST + 2); }
static void open_view(void) { change_screen(NATIVE_SCREEN_FIRST + 3); }
static void open_gameplay(void) { change_screen(NATIVE_SCREEN_FIRST + 4); }

/* The action button is item 0, so a screen opens with it selected. */
static void begin(s32 action_y, const char *action_label, void (*action)(void)) {
    item_count = 0;
    text_count = 0;
    MenuItem *item = add_item(MENU_ITEM_BUTTON, 0, action_y, action ? action : ROM_DONE, -1);
    item->label = action_label ? add_text(action_label) : WORD_DONE;
    /* The panel animates to this target: the ROM's GAME panel, growing upward,
     * with its 22 lines below the action button. */
    menu_state.left = 52;
    menu_state.right = 268;
    menu_state.top = 226 - 22 - action_y;
    menu_state.bottom = 226;
}

static s32 series_index(void) { return race_circuit == 3; }

static void step_series(void) { race_circuit = series_index() ? 0 : 3; }

static void start_arcade_race(void) {
    viewport = 1;
    change_screen(player_count < 2 ? 13 : 14);
}

static void link_vertical(s32 upper, s32 lower) {
    items[upper].neighbor[1] = lower;
    items[lower].neighbor[0] = upper;
}

static void build_options(void) {
    static const struct {
        void (*activate)(void);
        const char *text;
        s32 word;
    } links[8] = {
        {ROM_GAME_OPTIONS, 0, WORD_GAME}, {open_display, "DISPLAY", 0},
        {ROM_CONTROLLERS, 0, WORD_CONTROLLERS}, {open_graphics, "GRAPHICS", 0},
        {ROM_SOUND, 0, WORD_SOUND}, {open_scenery, "SCENERY", 0},
        {open_gameplay, "GAMEPLAY", 0}, {open_view, "VIEW", 0},
    };
    begin(144, 0, 0);
    for (s32 i = 0; i < 8; ++i) {
        MenuItem *item = add_item(MENU_ITEM_BUTTON, i & 1 ? 48 : -48, 46 + (i >> 1) * 24,
                                  links[i].activate, -1);
        item->label = links[i].text ? add_text(links[i].text) : links[i].word;
        /* Links wrap sideways and through DONE, like the START grid. */
        item->neighbor[0] = i < 2 ? 0 : i - 1;
        item->neighbor[1] = i >= 6 ? 0 : i + 3;
        item->neighbor[2] = item->neighbor[3] = (i ^ 1) + 1;
    }
    items[0].neighbor[0] = 7;
    items[0].neighbor[1] = 1;
}

static s32 count_rows(const Page *page) {
    s32 rows = 0;
    while (rows < PAGE_ROWS && page->rows[rows].label) ++rows;
    return rows;
}

static s32 is_arrow_row(const Row *option_row) {
    return option_row->style == ROW_NUMBER || option_row->style == ROW_SIGNED;
}

static MenuItem *add_word_plate(s16 word, s32 x, s32 y) {
    MenuItem *item = add_item(MENU_ITEM_TEXT, x, y, 0, -1);
    item->choice[0] = word;
    return item;
}

static void build_page(const Page *page) {
    s32 rows = count_rows(page);
    begin(48 + rows * 24, page->action_label, page->action);
    s32 above = 0; /* The action button, so the first row wraps up to it */
    for (s32 i = 0; i < rows; ++i) {
        const Row *option_row = &page->rows[i];
        s32 y = 48 + i * 24, first;
        if (option_row->style == ROW_CHOICE) {
            s32 value = lambo_option_value(option_row->option);
            first = item_count;
            MenuItem *item = add_item(MENU_ITEM_BUTTON, -48, y, step_row, option_row->option);
            item->label = add_text(option_row->label);
            item->availability = lambo_option_available(option_row->option) ? 0 : -1;
            add_plate(option_row->choices[value], 48, y);
        } else if (option_row->style == ROW_SERIES) {
            first = item_count;
            MenuItem *item = add_item(MENU_ITEM_BUTTON, -48, y, step_series, ITEM_SERIES);
            item->label = add_text(option_row->label);
            add_word_plate(series_index() ? WORD_PRO_SERIES : WORD_BASIC_SERIES, 48, y);
        } else if (option_row->style == ROW_DIFFICULTY) {
            first = item_count;
            MenuItem *item = add_item(MENU_ITEM_BUTTON, -48, y, ROM_TOGGLE_SETTING, ITEM_DIFFICULTY);
            item->label = WORD_DIFFICULTY;
            item->value = &chosen_difficulty;
            add_word_plate(chosen_difficulty ? WORD_EXPERT : WORD_NOVICE, 48, y);
        } else {
            s32 value = lambo_option_value(option_row->option);
            s16 availability = lambo_option_available(option_row->option) ? 0 : -1;
            /* The arrows sit on the value plate, so it is drawn first. */
            add_plate(format_number(numbers[i], value, option_row->style), 48, y);
            first = item_count;
            for (s32 side = 0; side < 2; ++side) {
                MenuItem *item = add_item(side ? MENU_ITEM_RIGHT : MENU_ITEM_LEFT,
                                          side ? 75 : 21, y, step_row, option_row->option);
                item->availability = availability;
                item->neighbor[side ? 2 : 3] = first + !side;
            }
            add_plate(option_row->label, -48, y);
        }
        link_vertical(above, first);
        if (is_arrow_row(option_row)) items[first + 1].neighbor[0] = above;
        if (items[above].kind == MENU_ITEM_LEFT) {
            items[above + 1].neighbor[1] = first;
            if (is_arrow_row(option_row)) {
                /* Stacked arrow rows keep the player's side. */
                items[above + 1].neighbor[1] = first + 1;
                items[first + 1].neighbor[0] = above + 1;
            }
        }
        above = first;
    }
    items[above].neighbor[1] = 0;
    if (items[above].kind == MENU_ITEM_LEFT) items[above + 1].neighbor[1] = 0;
    items[0].neighbor[0] = above;
}

/* The ROM's Arcade series buttons at their original places; each opens setup. */
static void open_arcade_basic(void) {
    race_circuit = 0;
    change_screen(ARCADE_SETUP_SCREEN);
}

static void open_arcade_pro(void) {
    race_circuit = 3;
    change_screen(ARCADE_SETUP_SCREEN);
}

static void build_arcade_screen(void) {
    item_count = 0;
    text_count = 0;
    MenuItem *basic = add_item(MENU_ITEM_BUTTON, -68, 146, open_arcade_basic, -1);
    basic->label = WORD_BASIC_SERIES;
    basic->neighbor[2] = 1;
    basic->neighbor[3] = 1;
    MenuItem *pro = add_item(MENU_ITEM_BUTTON, 68, 146, open_arcade_pro, -1);
    pro->label = WORD_PRO_SERIES;
    pro->neighbor[2] = 0;
    pro->neighbor[3] = 0;
}

/* After a single race: the original's DONE, and RACE AGAIN where the results of a
 * race for three or four players have it. */
void restart_race(void);
static void race_again(void) { restart_race(); }

static void build_results(void) {
    item_count = 0;
    text_count = 0;
    MenuItem *done = add_item(MENU_ITEM_BUTTON, 48, 185, ROM_CONTINUE, -1);
    done->label = WORD_DONE;
    done->neighbor[2] = done->neighbor[3] = 1;
    MenuItem *again = add_item(MENU_ITEM_BUTTON, -48, 185, race_again, -1);
    again->label = WORD_RACE_AGAIN;
    again->neighbor[2] = again->neighbor[3] = 0;
}

/* Item list for a port-owned screen, or null for a ROM screen. */
MenuItem *native_options_items(s32 screen) {
    if (screen == ARCADE_SERIES_SCREEN) build_arcade_screen();
    else if (screen == NATIVE_SCREEN_OPTIONS) build_options();
    else if (native_options_screen(screen)) build_page(&pages[screen - NATIVE_SCREEN_FIRST]);
    else if (screen == SCREEN_RESULTS && race_mode == MODE_SINGLE_RACE && player_count < 3 && lambo_quick_restart()) build_results();
    else return 0;
    items[item_count].kind = -1;
    return items;
}

/* The ROM's plates take an index into menu_words. A port string is lent the
 * empty word 72, which no ROM item uses, for the duration of the walk. */
s32 native_options_word(s32 word) {
    if (word < PORT_WORD) return word;
    if (!word_borrowed) spare_word = menu_words[WORD_SPARE];
    word_borrowed = 1;
    menu_words[WORD_SPARE] = texts[word - PORT_WORD];
    return WORD_SPARE;
}

void native_options_release_words(void) {
    if (word_borrowed) menu_words[WORD_SPARE] = spare_word;
    word_borrowed = 0;
}

/* Left or right on a choice row. Returns whether the press was used. */
s32 native_options_adjust(s32 direction) {
    if (!native_options_screen(menu_state.screen) || direction < 2 ||
        menu_state.items[menu_state.item].kind != MENU_ITEM_BUTTON) return 0;
    const s16 option = item_options[menu_state.item];
    if (option < 0 && option != ITEM_SERIES && option != ITEM_DIFFICULTY) return 0;
    if (option == ITEM_SERIES) step_series();
    else if (option == ITEM_DIFFICULTY) toggle_setting_button();
    else lambo_option_step(option, direction == 2 ? -1 : 1);
    return 1;
}

/* Called before the ROM's screen switch, which has no case for these ids.
 * Repeats the ROM's OPTIONS case. Returns whether the screen was drawn. */
s32 native_options_frame(void) {
    s32 screen = menu_state.screen;
    if (!native_options_screen(screen)) return 0;
    const Page *page = &pages[screen - NATIVE_SCREEN_FIRST];
    /* A full page reaches the logo, so leave it out as the ROM's CAR and
     * CHAMPIONSHIP screens do for their tall panels. */
    if (count_rows(page) < PAGE_ROWS)
        draw_picture_in_pieces(menu_options_logo, 36, 20, 64, 16, 256, 48, 256);
    const s32 title_word = native_options_title_word(screen);
    const char *title = menu_words[title_word];
    menu_words[title_word] = page->title;
    draw_menu_panel();
    menu_words[title_word] = title;
    draw_plain_area(6, 30, -6, -6);
    draw_menu_items();
    return 1;
}
#endif
