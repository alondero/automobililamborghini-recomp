#ifndef LAMBO_GUEST_MENU_INPUT_H
#define LAMBO_GUEST_MENU_INPUT_H

/* USA menu state, compiled for big-endian MIPS. Unknown fields stay unnamed.
 * The game thread owns these fields during the pre-race menu dispatcher. */
typedef signed char MenuS8;
typedef unsigned char MenuU8;
typedef signed short MenuS16;
typedef unsigned short MenuU16;
typedef signed int MenuS32;
typedef unsigned int MenuU32;

typedef struct {
    MenuU16 buttons;
    MenuS8 x, y;
    MenuU8 unknown_04[2];
} MenuPad;

/* What an item draws. A negative kind ends a screen's item list. */
enum menu_item_kind {
    MENU_ITEM_TEXT = 0,         /* value plate; never selectable */
    MENU_ITEM_BUTTON = 1,       /* 96-pixel plate */
    MENU_ITEM_UP = 2, MENU_ITEM_DOWN = 3, MENU_ITEM_LEFT = 4, MENU_ITEM_RIGHT = 5,
    MENU_ITEM_SMALL_BUTTON = 6  /* 56-pixel plate */
};

typedef struct {
    MenuS16 kind;
    MenuS16 availability; /* negative: greyed and skipped; else its own index */
    void (*activate)(void);
    volatile MenuS16 *value;
    MenuS16 x, y;          /* from the panel's centre line and top edge */
    MenuS16 neighbor[4]; /* up, down, left, right; -1 means no neighbor */
    /* Indices into menu_words. A text item with a nonzero label shows its value
     * as a number; with a zero label it shows choice[*value]. */
    MenuS16 label, choice[3];
} MenuItem;

typedef struct {
    MenuS16 screen, next_screen, history_depth;
    MenuU8 unknown_06[2];
    MenuS16 history[16];
    MenuItem *items;
    MenuS16 item, next_item, transition, highlight;
    MenuS16 logo, screen_delta, highlight_delta, logo_delta;
    MenuS16 left, top, right, bottom;             /* the panel moves to these */
    MenuS16 shown_left, shown_top, shown_right, shown_bottom;
    MenuS16 title_timer;
    MenuS16 port, typing, cursor_x, cursor_y, character, target_x, target_y, name_length;
} MenuState;

_Static_assert(sizeof(MenuPad) == 6, "menu pad stride");
_Static_assert(sizeof(MenuItem) == 32, "menu item stride");
_Static_assert(__builtin_offsetof(MenuItem, neighbor) == 0x10, "menu item links");
_Static_assert(__builtin_offsetof(MenuItem, x) == 0x0c, "menu item position");
_Static_assert(__builtin_offsetof(MenuItem, label) == 0x18, "menu item words");
_Static_assert(__builtin_offsetof(MenuState, items) == 0x28, "menu item pointer");
_Static_assert(__builtin_offsetof(MenuState, shown_left) == 0x44, "drawn panel");
_Static_assert(__builtin_offsetof(MenuState, port) == 0x4e, "menu input port");
_Static_assert(__builtin_offsetof(MenuState, name_length) == 0x5c, "name cursor");

extern volatile MenuState menu_state;
extern volatile MenuPad menu_pads[4];
extern volatile MenuU16 menu_pressed[4], menu_consumed[4];
extern volatile MenuS16 menu_repeat[4], menu_back_enabled[];
extern volatile MenuS16 menu_selected_player, menu_default_port;
extern volatile MenuS16 menu_velocity_x, menu_velocity_y;
extern volatile MenuS16 menu_transition_busy, menu_game_state;
extern volatile MenuU8 menu_names[];
extern double lambo_get_menu_stick_sensitivity(void);
extern void func_80066F84(MenuS32, float, MenuS32, MenuS32, MenuS32);
extern void func_8003CD84(void);
void func_800427D4(void);

/* Item renderer, guest/menu_items.c. */
typedef struct { MenuU32 w0, w1; } MenuGfx;
extern MenuGfx *volatile menu_gfx;
extern MenuItem *volatile menu_screen_items[];
extern const char *volatile menu_words[];
extern void func_8004A25C(MenuS32 label, MenuS32 width, MenuS32 x, MenuS32 y, MenuS32 availability);
extern void func_8004AC90(MenuS32 choice0, MenuS32 choice1, MenuS32 choice2, MenuS32 x, MenuS32 y, MenuS32 value);
extern void func_8004AFD8(MenuS32 direction, MenuS32 x, MenuS32 y, MenuS32 availability);
extern void func_8004DB08(MenuS32 value, MenuS32 digits, MenuS32 trim);
extern void func_8004A9B8(void);
void func_80042270(void);
#endif
