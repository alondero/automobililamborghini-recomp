#include "native_options.h"

#ifdef LAMBO_STOCK_OPTIONS
/* The Miyoo build has its own OPTIONS page (docs/MIYOO.md), so the game keeps
 * its original OPTIONS screens and no port screen can be opened. */
MenuItem *native_options_items(MenuS32 screen) { (void)screen; return 0; }
MenuS32 native_options_word(MenuS32 word) { return word; }
void native_options_release_words(void) {}
MenuS32 native_options_adjust(MenuS32 direction) { (void)direction; return 0; }
MenuS32 native_options_frame(void) { return 0; }
#else
#include "option_ids.h"

/* Port settings on the game's own OPTIONS screens. This file only lays out the
 * ROM's item records and calls the ROM's panel, plate, arrow and font routines.
 * The host owns every value; see docs/native-options-menu.md.
 *
 * Guest patch data is not in a save state. Nothing here may hold state: every
 * record below is rebuilt from the host and menu_state before each use. */
extern MenuS32 lambo_option_value(MenuS32 option);
extern MenuS32 lambo_option_available(MenuS32 option);
extern void lambo_option_step(MenuS32 option, MenuS32 direction);
extern void func_800383A8(MenuS32 screen); /* open a screen, recording Back */
extern void func_800454DC(const void *image, MenuS32 x, MenuS32 y, MenuS32 unknown_3,
                          MenuS32 unknown_4, MenuS32 width, MenuS32 height, MenuS32 unknown_7);
extern void func_800486D8(void); /* panel frame and title */
extern void func_80049024(MenuS32 left, MenuS32 top, MenuS32 right, MenuS32 bottom);
extern const MenuU8 menu_options_logo[];

/* ROM words this menu reuses. */
enum { WORD_SPARE = 72, WORD_TITLES = 72, WORD_CONTROLLERS = 36, WORD_DONE = 29,
       WORD_GAME = 30, WORD_SOUND = 31 };
/* Item words at and above this index name an entry of texts[]. */
enum { PORT_WORD = 0x400 };
#define ROM_CALLBACK(address) ((void (*)(void))(address))
#define ROM_DONE ROM_CALLBACK(0x8003eacc)

enum { ROW_CHOICE, ROW_NUMBER, ROW_SIGNED };
typedef struct {
    const char *label;
    MenuS16 option, style;
    const char *const *choices;
} Row;
/* The most rows that fit above DONE. It also sizes the scratch below. */
enum { PAGE_ROWS = 5, PAGE_ITEMS = 1 + PAGE_ROWS * 4 + 1 };
typedef struct {
    const char *title;
    Row rows[PAGE_ROWS];
} Page;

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

static const Page pages[NATIVE_SCREEN_COUNT] = {
    {"[[[[DISPLAY[[[[", {
        {"WINDOW MODE", OPTION_WINDOW_MODE, ROW_CHOICE, window_modes},
        {"WINDOW SIZE", OPTION_WINDOW_SIZE, ROW_CHOICE, window_sizes},
        {"ASPECT RATIO", OPTION_ASPECT_RATIO, ROW_CHOICE, aspect_ratios},
        {"HUD POSITION", OPTION_HUD_POSITION, ROW_CHOICE, hud_positions},
        {"HDR", OPTION_HDR, ROW_CHOICE, off_on}}},
    {"[[[GRAPHICS[[[", {
        {"RESOLUTION", OPTION_RESOLUTION, ROW_CHOICE, resolutions},
        {"SUPERSAMPLE", OPTION_SUPERSAMPLING, ROW_CHOICE, samples},
        {"ANTI-ALIASING", OPTION_ANTIALIASING, ROW_CHOICE, antialiasing},
        {"FRAME RATE", OPTION_FRAME_RATE, ROW_CHOICE, frame_rates},
        {"FRAME LIMIT", OPTION_FRAME_LIMIT, ROW_NUMBER, 0}}},
    {"[[[[SCENERY[[[[", {
        {"TRACK DETAIL", OPTION_TRACK_DETAIL, ROW_CHOICE, track_details},
        {"DRAW DISTANCE", OPTION_DRAW_DISTANCE, ROW_CHOICE, draw_distances},
        {"FOG", OPTION_FOG, ROW_NUMBER, 0},
        {"3-4P FOG", OPTION_SPLIT_FOG, ROW_CHOICE, split_fog},
        {"3-4P SKY", OPTION_SPLIT_SKY, ROW_CHOICE, off_on}}},
    {"[[[[[VIEW[[[[[", {
        {"DISTANCE", OPTION_CAMERA_DISTANCE, ROW_NUMBER, 0},
        {"HEIGHT", OPTION_CAMERA_HEIGHT, ROW_NUMBER, 0},
        {"WIDE ANGLE", OPTION_FIELD_OF_VIEW, ROW_SIGNED, 0},
        {"CAR DETAILS", OPTION_CAR_DETAILS, ROW_CHOICE, off_on},
        {"BLUE HUD BAR", OPTION_BLUE_HUD_BAR, ROW_CHOICE, off_on}}},
    {"[[[GAMEPLAY[[[", {
        {"CARS PER RACE", OPTION_RACE_CARS, ROW_NUMBER, 0},
        {"AUTO PITS", OPTION_AUTO_PIT_STOPS, ROW_CHOICE, off_on},
        {"SLIP RUMBLE", OPTION_SLIP_RUMBLE, ROW_CHOICE, off_on},
        {"MENU STICK", OPTION_MENU_STICK, ROW_NUMBER, 0}}},
};

/* Scratch for one screen: DONE, each row's two to four items, a terminator.
 * Kept in .data because the patch image must have no .bss. */
#define SCRATCH __attribute__((section(".data")))
static SCRATCH MenuItem items[PAGE_ITEMS];
static SCRATCH MenuS16 item_options[PAGE_ITEMS];
static SCRATCH const char *texts[PAGE_ROWS * 2];
static SCRATCH char numbers[PAGE_ROWS][8];
static SCRATCH MenuS16 item_count, text_count, word_borrowed;
static SCRATCH const char *spare_word;

static MenuItem *add_item(MenuS32 kind, MenuS32 x, MenuS32 y, void (*activate)(void), MenuS32 option) {
    MenuItem *item = &items[item_count];
    item_options[item_count++] = option;
    item->kind = kind;
    item->availability = 0;
    item->activate = activate;
    item->value = 0;
    item->x = x;
    item->y = y;
    for (MenuS32 i = 0; i < 4; ++i) item->neighbor[i] = -1;
    item->label = 0;
    for (MenuS32 i = 0; i < 3; ++i) item->choice[i] = 0;
    return item;
}

static MenuS16 add_text(const char *text) {
    texts[text_count] = text;
    return PORT_WORD + text_count++;
}

static MenuItem *add_plate(const char *text, MenuS32 x, MenuS32 y) {
    MenuItem *item = add_item(MENU_ITEM_TEXT, x, y, 0, -1);
    item->choice[0] = add_text(text);
    return item;
}

static const char *format_number(char *out, MenuS32 value, MenuS32 style) {
    char *cursor = out;
    MenuU32 magnitude = value < 0 ? -(MenuU32)value : (MenuU32)value;
    if (magnitude > 9999) magnitude = 9999;
    if (value < 0) *cursor++ = '-';
    else if (style == ROW_SIGNED && value > 0) *cursor++ = '+';
    MenuU32 unit = 1;
    while (magnitude / unit >= 10) unit *= 10;
    for (; unit; unit /= 10) *cursor++ = (char)('0' + magnitude / unit % 10);
    *cursor = 0;
    return out;
}

static void step_row(void) {
    lambo_option_step(item_options[menu_state.item],
                      menu_state.items[menu_state.item].kind == MENU_ITEM_LEFT ? -1 : 1);
}

static void open_display(void) { func_800383A8(NATIVE_SCREEN_FIRST); }
static void open_graphics(void) { func_800383A8(NATIVE_SCREEN_FIRST + 1); }
static void open_scenery(void) { func_800383A8(NATIVE_SCREEN_FIRST + 2); }
static void open_view(void) { func_800383A8(NATIVE_SCREEN_FIRST + 3); }
static void open_gameplay(void) { func_800383A8(NATIVE_SCREEN_FIRST + 4); }

/* DONE is item 0, so a screen opens with it selected as the ROM's do. */
static void begin(MenuS32 done_y) {
    item_count = 0;
    text_count = 0;
    add_item(MENU_ITEM_BUTTON, 0, done_y, ROM_DONE, -1)->label = WORD_DONE;
    /* The panel animates to this target: the ROM's GAME panel, growing upward,
     * with its 22 lines below DONE. */
    menu_state.left = 52;
    menu_state.right = 268;
    menu_state.top = 226 - 22 - done_y;
    menu_state.bottom = 226;
}

static void link_vertical(MenuS32 upper, MenuS32 lower) {
    items[upper].neighbor[1] = lower;
    items[lower].neighbor[0] = upper;
}

static void build_options(void) {
    static const struct {
        void (*activate)(void);
        const char *text;
        MenuS32 word;
    } links[8] = {
        {ROM_CALLBACK(0x8003eb78), 0, WORD_GAME}, {open_display, "DISPLAY", 0},
        {ROM_CALLBACK(0x8003ebc8), 0, WORD_CONTROLLERS}, {open_graphics, "GRAPHICS", 0},
        {ROM_CALLBACK(0x8003eba0), 0, WORD_SOUND}, {open_scenery, "SCENERY", 0},
        {open_gameplay, "GAMEPLAY", 0}, {open_view, "VIEW", 0},
    };
    begin(144);
    for (MenuS32 i = 0; i < 8; ++i) {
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

static MenuS32 count_rows(const Page *page) {
    MenuS32 rows = 0;
    while (rows < PAGE_ROWS && page->rows[rows].label) ++rows;
    return rows;
}

static void build_page(const Page *page) {
    MenuS32 rows = count_rows(page);
    begin(48 + rows * 24);
    MenuS32 above = 0; /* DONE, so the first row wraps up to it */
    for (MenuS32 i = 0; i < rows; ++i) {
        const Row *row = &page->rows[i];
        MenuS32 y = 48 + i * 24, first;
        MenuS32 value = lambo_option_value(row->option);
        MenuS16 availability = lambo_option_available(row->option) ? 0 : -1;
        if (row->style == ROW_CHOICE) {
            first = item_count;
            MenuItem *item = add_item(MENU_ITEM_BUTTON, -48, y, step_row, row->option);
            item->label = add_text(row->label);
            item->availability = availability;
            add_plate(row->choices[value], 48, y);
        } else {
            /* The arrows sit on the value plate, so it is drawn first. */
            add_plate(format_number(numbers[i], value, row->style), 48, y);
            first = item_count;
            for (MenuS32 side = 0; side < 2; ++side) {
                MenuItem *item = add_item(side ? MENU_ITEM_RIGHT : MENU_ITEM_LEFT,
                                          side ? 75 : 21, y, step_row, row->option);
                item->availability = availability;
                item->neighbor[side ? 2 : 3] = first + !side;
            }
            add_plate(row->label, -48, y);
        }
        link_vertical(above, first);
        if (row->style != ROW_CHOICE) items[first + 1].neighbor[0] = above;
        if (items[above].kind == MENU_ITEM_LEFT) {
            items[above + 1].neighbor[1] = first;
            if (row->style != ROW_CHOICE) {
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

/* Item list for a port-owned screen, or null for a ROM screen. */
MenuItem *native_options_items(MenuS32 screen) {
    if (screen == NATIVE_SCREEN_OPTIONS) build_options();
    else if (native_options_screen(screen)) build_page(&pages[screen - NATIVE_SCREEN_FIRST]);
    else return 0;
    items[item_count].kind = -1;
    return items;
}

/* The ROM's plates take an index into menu_words. A port string is lent the
 * empty word 72, which no ROM item uses, for the duration of the walk. */
MenuS32 native_options_word(MenuS32 word) {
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
MenuS32 native_options_adjust(MenuS32 direction) {
    if (!native_options_screen(menu_state.screen) || direction < 2 ||
        menu_state.items[menu_state.item].kind != MENU_ITEM_BUTTON ||
        item_options[menu_state.item] < 0) return 0;
    lambo_option_step(item_options[menu_state.item], direction == 2 ? -1 : 1);
    return 1;
}

/* Called before the ROM's screen switch, which has no case for these ids.
 * Repeats the ROM's OPTIONS case. Returns whether the screen was drawn. */
MenuS32 native_options_frame(void) {
    MenuS32 screen = menu_state.screen;
    if (!native_options_screen(screen)) return 0;
    const Page *page = &pages[screen - NATIVE_SCREEN_FIRST];
    /* A full page reaches the logo, so leave it out as the ROM's CAR and
     * CHAMPIONSHIP screens do for their tall panels. */
    if (count_rows(page) < PAGE_ROWS)
        func_800454DC(menu_options_logo, 36, 20, 64, 16, 256, 48, 256);
    const char *title = menu_words[WORD_TITLES + screen];
    menu_words[WORD_TITLES + screen] = page->title;
    func_800486D8();
    menu_words[WORD_TITLES + screen] = title;
    func_80049024(6, 30, -6, -6);
    func_80042270();
    return 1;
}
#endif
