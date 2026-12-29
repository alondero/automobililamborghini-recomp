#include "menu_input.h"
#include "native_options.h"

/* Recovered from ROM 0x42270..0x427D4 (runtime 0x80041670). Draws one frame of
 * the current screen's item list and runs menu input for the selected item.
 * Input runs inside the walk, before that item is drawn, so a press changes
 * the state every later item sees. Evidence: docs/native-options-menu.md. */

static s32 panel_center(void) {
    return menu_state.left + ((menu_state.right - menu_state.left) >> 1);
}

static MenuItem *current(void) { return &menu_state.items[menu_state.item]; }

/* The selected item handles input. Every available item records its index,
 * which the plate artwork compares with the selection. */
static void update_selectable(void) {
    if (menu_state.next_item == menu_state.item) handle_menu_input();
    if (current()->availability >= 0) current()->availability = menu_state.item;
}

static void draw_button(s32 width) {
    update_selectable();
    draw_menu_button(native_options_word(current()->label), width, current()->x + panel_center(),
                  current()->y + menu_state.top, current()->availability);
}

static void draw_arrow(void) {
    update_selectable();
    draw_menu_arrow(current()->kind - MENU_ITEM_UP, current()->x + panel_center(),
                  current()->y + menu_state.top, current()->availability);
}

static void draw_text(void) {
    if (current()->label == 0) {
        s16 value = current()->value ? *current()->value : 0;
        draw_menu_value(native_options_word(current()->choice[0]), current()->choice[1],
                      current()->choice[2], current()->x + panel_center(),
                      current()->y + menu_state.top, value);
        return;
    }
    /* The ROM passes the number through the shared menu scratch halfword. */
    scratch = *current()->value;
    write_number(scratch, 4, 1);
    draw_menu_value(0, 0, 0, current()->x + panel_center(),
                  current()->y + menu_state.top, -1);
}

static void emit(u32 w0, u32 w1) {
    MenuGfx *const command = (MenuGfx *)display_list_cursor;
    display_list_cursor = (u32)(command + 1);
    command->w0 = w0;
    command->w1 = w1;
}

__attribute__((section(".recomp_patch")))
void draw_menu_items(void) {
    menu_state.item = 0;
    MenuItem *items = native_options_items(menu_state.screen);
    menu_state.items = items ? items : menu_screen_items[menu_state.screen];
    emit(0xba000e02, 0x8000);                                   /* G_MDSFT_TEXTLUT: RGBA16 */
    emit(0xfa000000, 0x18181800 | (menu_state.transition & 0xff)); /* text alpha */

    while (current()->kind >= 0) {
        switch (current()->kind) {
        case MENU_ITEM_TEXT: draw_text(); break;
        case MENU_ITEM_BUTTON: draw_button(96); break;
        case MENU_ITEM_SMALL_BUTTON: draw_button(56); break;
        case MENU_ITEM_UP: case MENU_ITEM_DOWN:
        case MENU_ITEM_LEFT: case MENU_ITEM_RIGHT: draw_arrow(); break;
        default: break;
        }
        ++menu_state.item;
    }
    native_options_release_words();

    if (menu_state.next_item == 100) { /* name entry owns the cursor */
        handle_menu_input();
        draw_name_cursor();
    }
}
