#include "menu_input.h"
#include "native_options.h"

/* Recovered from ROM 0x427D4..0x4384C, including the old split at 0x42C4C.
 * The host supplies only sensitivity. Each original input read samples it
 * separately, preserving live setting changes without altering shared pads.
 * Port option screens add two behaviors: Back is always enabled, and a side
 * press with no neighbor steps a choice row. See docs/native-options-menu.md. */
static s32 scaled_stick(s32 value) {
    double scale = lambo_get_menu_stick_sensitivity();
    if (!(scale > 1.0)) return value;
    double scaled = value * scale;
    s32 rounded = (s32)(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
    if (rounded > 127) rounded = 127;
    if (rounded < -127) rounded = -127;
    return rounded;
}

static s16 cursor_velocity(s32 raw, s32 limit) {
    if (raw > 0) {
        raw -= 7;
        if (raw < 0) raw = 0;
        else if (raw > limit) raw = limit;
    } else {
        raw += 7;
        if (raw > 0) raw = 0;
        else if (raw < -limit) raw = -limit;
    }
    return (s16)raw;
}

static void consume(u16 mask) {
    consumed_buttons(menu_state.port) |= mask;
    pressed_buttons(menu_state.port) &= (u16)~mask;
}

static void sound(s32 id, float volume, s32 pitch) {
    play_sound(id, volume, pitch, 0x40, 0);
}

static void move_item(s32 direction) {
    s16 next = menu_state.items[menu_state.item].neighbor[direction];
    if (next == -1) {
        /* A choice row on a port screen takes left and right as previous/next. */
        if (native_options_adjust(direction)) sound(0x34, 0.5f, 0x5dc0);
        return;
    }
    /* Up plays its sound before changing state; the other directions after.
     * The sound callback may inspect menu state, so keep that ordering. */
    if (direction == 0) sound(0x34, 0.5f, 0x5dc0);
    menu_state.next_item = menu_state.items[menu_state.item].neighbor[direction];
    if (direction == 0 && menu_state.next_item == 100) {
        menu_state.typing = 1;
        menu_state.cursor_y = menu_state.bottom - 0x38;
        menu_repeat(menu_state.port) = 0;
        return;
    }
    while (menu_state.items[menu_state.next_item].availability < 0)
        menu_state.next_item = menu_state.items[menu_state.next_item].neighbor[direction];
    menu_state.highlight = 255;
    menu_state.highlight_delta = -8;
    if (direction != 0) sound(0x34, 0.5f, 0x5dc0);
}

static void update_typing(void) {
    menu_velocity_x = cursor_velocity(scaled_stick(menu_pads[menu_state.port].x), 48);
    if (menu_velocity_x == 0 && (menu_pads[menu_state.port].buttons & (PAD_LEFT | PAD_RIGHT)))
        menu_velocity_x = (menu_pads[menu_state.port].buttons & PAD_LEFT) ? -48 : 48;
    menu_state.cursor_x += menu_velocity_x >> 3;
    if (menu_state.cursor_x > menu_state.right - 22)
        menu_state.cursor_x = menu_state.right - 22;
    if (menu_state.cursor_x < menu_state.left + 22)
        menu_state.cursor_x = menu_state.left + 22;

    menu_velocity_y = cursor_velocity(scaled_stick(menu_pads[menu_state.port].y), 32);
    if (menu_velocity_y == 0 && (menu_pads[menu_state.port].buttons & (PAD_UP | PAD_DOWN)))
        menu_velocity_y = (menu_pads[menu_state.port].buttons & PAD_DOWN) ? -32 : 32;
    menu_state.cursor_y -= menu_velocity_y >> 3;
    if (menu_state.cursor_y < menu_state.top + 76)
        menu_state.cursor_y = menu_state.top + 76;
    if (menu_state.cursor_y > menu_state.bottom - 52) {
        menu_state.typing = 0;
        menu_repeat(menu_state.port) = 1;
        if (scaled_stick(menu_pads[menu_state.port].x) >= 51) consume(PAD_RIGHT);
        if (scaled_stick(menu_pads[menu_state.port].x) < -50) consume(PAD_LEFT);
        if (menu_state.cursor_x < 110) menu_state.next_item = 2;
        else if (menu_state.cursor_x >= 211) menu_state.next_item = 0;
        else menu_state.next_item = 1;
    }
    if (menu_velocity_x == 0 && menu_velocity_y == 0 && menu_state.character > 0) {
        if (menu_state.cursor_x > menu_state.target_x) --menu_state.cursor_x;
        if (menu_state.cursor_x < menu_state.target_x) ++menu_state.cursor_x;
        if (menu_state.cursor_y > menu_state.target_y) --menu_state.cursor_y;
        if (menu_state.cursor_y < menu_state.target_y) ++menu_state.cursor_y;
    }
    if (menu_state.name_length == 12) {
        menu_state.typing = 0;
        menu_state.next_item = 2;
        menu_repeat(menu_state.port) = 1;
    }
    if (pressed_buttons(menu_state.port) & BUTTON_A) {
        consume(BUTTON_A);
        sound(0x38, 0.5f, 0x3e80);
        menu_names[selecting_player * 13 + menu_state.name_length] = (u8)menu_state.character;
        ++menu_state.name_length;
        menu_names[selecting_player * 13 + menu_state.name_length] = 0;
    }
}

__attribute__((section(".recomp_patch")))
void handle_menu_input(void) {
    if ((menu_state.screen >= 13 && menu_state.screen < 18) ||
        (menu_state.screen >= 21 && menu_state.screen < 25))
        menu_state.port = selecting_player - 1;
    else menu_state.port = menu_port;

    if (menu_state.typing != 0) {
        update_typing();
        return;
    }
    /* This scratch halfword is shared with other menu/pit code and is an
     * observable guest write, not a local button snapshot. */
    scratch = pressed_buttons(menu_state.port);
    if (menu_state.transition >= 201 && menu_state.screen == menu_state.next_screen) {
        if ((scratch & BUTTON_B) && menu_state.screen == menu_state.next_screen &&
            (native_options_screen(menu_state.screen) || menu_back_enabled[menu_state.screen] != 0)) {
            /* Back consumes before deciding whether there is history. */
            consume(BUTTON_B);
            if (menu_state.history_depth != 0) {
                menu_state.history_depth = (s16)(menu_state.history_depth - 1);
                menu_state.next_screen = menu_state.history[menu_state.history_depth];
                menu_state.history[menu_state.history_depth] = -1;
                menu_state.screen_delta = -32;
                menu_state.highlight_delta = 0;
                menu_state.highlight = 0;
                sound(0x31, 0.4f, 0x6590);
                return;
            }
        }
        if (scratch & BUTTONS_CONFIRM) {
            scratch &= BUTTONS_CONFIRM;
            consume((u16)scratch);
            sound(0x38, 0.5f, 0x3e80);
            if (menu_state.screen == menu_state.next_screen)
                menu_state.items[menu_state.item].activate();
        } else if (scratch & PAD_UP) {
            consume(PAD_UP); move_item(0);
        } else if (scratch & PAD_DOWN) {
            consume(PAD_DOWN); move_item(1);
        } else if (scratch & PAD_LEFT) {
            consume(PAD_LEFT); move_item(2);
        } else if (scratch & PAD_RIGHT) {
            consume(PAD_RIGHT); move_item(3);
        }
    } else if (menu_state.screen != menu_state.next_screen && menu_state.transition == 0) {
        if (menu_state.next_screen >= 0) {
            sound(0x30, 0.5f, 0x4e20);
            set_up_menu_screen();
        } else if (fade_level == 0) game_state = -menu_state.next_screen;
    }
}
