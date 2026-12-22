#ifndef LAMBO_GUEST_NATIVE_OPTIONS_H
#define LAMBO_GUEST_NATIVE_OPTIONS_H
#include "menu_input.h"

/* Port screens follow the ROM's last screen id, 31. The ROM's title words end
 * at 72+36, so 36 is the last id whose title can be borrowed. */
enum { NATIVE_SCREEN_OPTIONS = 4, NATIVE_SCREEN_FIRST = 32, NATIVE_SCREEN_COUNT = 5 };

static inline int native_options_screen(MenuS32 screen) {
    return screen >= NATIVE_SCREEN_FIRST && screen < NATIVE_SCREEN_FIRST + NATIVE_SCREEN_COUNT;
}
MenuItem *native_options_items(MenuS32 screen);
MenuS32 native_options_word(MenuS32 word);
void native_options_release_words(void);
MenuS32 native_options_adjust(MenuS32 direction);
MenuS32 native_options_frame(void);
#endif
