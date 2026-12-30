#ifndef LAMBO_GUEST_MENU_INPUT_H
#define LAMBO_GUEST_MENU_INPUT_H

#include "guest_globals.h"

/* USA menu state, compiled for big-endian MIPS. Unknown fields stay unnamed.
 * The game thread owns these fields during the pre-race menu dispatcher. */

typedef struct {
    u16 buttons;
    s8 x, y;
    u8 unknown_04[2];
} MenuPad;

/* What an item draws. A negative kind ends a screen's item list. */
enum menu_item_kind {
    MENU_ITEM_TEXT = 0,         /* value plate; never selectable */
    MENU_ITEM_BUTTON = 1,       /* 96-pixel plate */
    MENU_ITEM_UP = 2, MENU_ITEM_DOWN = 3, MENU_ITEM_LEFT = 4, MENU_ITEM_RIGHT = 5,
    MENU_ITEM_SMALL_BUTTON = 6  /* 56-pixel plate */
};

typedef struct {
    s16 kind;
    s16 availability; /* negative: greyed and skipped; else its own index */
    void (*activate)(void);
    volatile s16 *value;
    s16 x, y;          /* from the panel's centre line and top edge */
    s16 neighbor[4]; /* up, down, left, right; -1 means no neighbor */
    /* Indices into menu_words. A text item with a nonzero label shows its value
     * as a number; with a zero label it shows choice[*value]. */
    s16 label, choice[3];
} MenuItem;

typedef struct {
    s16 screen, next_screen, history_depth;
    u8 unknown_06[2];
    s16 history[16];
    MenuItem *items;
    s16 item, next_item, transition, highlight;
    s16 logo, screen_delta, highlight_delta, logo_delta;
    s16 left, top, right, bottom;             /* the panel moves to these */
    s16 shown_left, shown_top, shown_right, shown_bottom;
    s16 title_timer;
    s16 port, typing, cursor_x, cursor_y, character, target_x, target_y, name_length;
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

/* The items of the screens that code changes, as the ROM's tables have them.
 * A value plate follows the button that changes it. */
#define items_of(address) ((volatile MenuItem *)(address))
#define PLAYER_ITEMS items_of(0x801ea3a0u)
#define MODE_ITEMS items_of(0x801ea480u)
#define ARCADE_ITEMS items_of(0x801ea520u)
#define TIME_TRIAL_ITEMS items_of(0x801ea6a0u)
#define CIRCUIT_ITEMS items_of(0x801ea760u)
#define CAR_ITEMS items_of(0x801ea8a0u)
#define CONTROLLER_ITEMS items_of(0x801eab40u)
#define OPTION_ITEMS items_of(0x801eada0u)
#define CHAMPIONSHIP_ITEMS items_of(0x801eae40u)
#define NAME_ITEMS items_of(0x801eb140u)
enum { MODE_TIME_TRIALS = 3 };                          /* after arcade, championship, single race */
enum { ARCADE_SERIES_SCREEN = 11 };
enum { ARCADE_DIRECTION = 9 };
enum { TIME_TRIAL_DIRECTION = 3 };
enum { CIRCUIT_DIRECTION = 7 };
enum { CAR_GEARBOX = 3, CAR_GEARBOX_VALUE };
enum {
    CONTROLLER_TYPE = 3, CONTROLLER_TYPE_VALUE, CONTROLLER_SOCKET,
    CONTROLLER_STEERING, CONTROLLER_STEERING_VALUE      /* full or semi-analog */
};
enum { OPTION_SAVE = 3 };
enum {
    ROUND_ADD = 1, ROUND_REMOVE = 2, ROUND_LAPS = 12, ROUND_PIT_STOPS = 15, ROUND_PIT_STOPS_VALUE,
    ROUND_DIRECTION, ROUND_DIRECTION_VALUE
};
enum { NAME_SPACE = 1 };

extern volatile MenuState menu_state;
extern volatile MenuPad menu_pads[4];
extern volatile s16 menu_back_enabled[];
#define selecting_player viewport      /* 1 to 4 */
extern volatile s16 menu_velocity_x, menu_velocity_y;
extern volatile u8 menu_names[];
extern void set_up_menu_screen(void);
void handle_menu_input(void);

/* Item renderer, guest/menu_items.c. */
typedef struct { u32 w0, w1; } MenuGfx;
extern MenuItem *volatile menu_screen_items[];
extern const char *volatile menu_words[];
extern void draw_menu_button(s32 label, s32 width, s32 x, s32 y, s32 availability);
extern void draw_menu_value(s32 choice0, s32 choice1, s32 choice2, s32 x, s32 y, s32 value);
extern void draw_menu_arrow(s32 direction, s32 x, s32 y, s32 availability);
extern void draw_name_cursor(void);
void draw_menu_items(void);
#endif
