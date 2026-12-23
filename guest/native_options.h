#ifndef LAMBO_GUEST_NATIVE_OPTIONS_H
#define LAMBO_GUEST_NATIVE_OPTIONS_H
#include "menu_input.h"

/* Port screens follow the ROM's last screen id, 31. The ROM's title words end
 * at 72+36, so 36 is the last id whose title can be borrowed. */
enum { NATIVE_SCREEN_OPTIONS = 4, NATIVE_SCREEN_FIRST = 32, NATIVE_SCREEN_COUNT = 5 };

static inline int native_options_screen(s32 screen) {
    return screen >= NATIVE_SCREEN_FIRST && screen < NATIVE_SCREEN_FIRST + NATIVE_SCREEN_COUNT;
}
#ifdef LAMBO_GUEST_VANILLA
/* The original screens only. */
static inline MenuItem *native_options_items(s32 screen) { return 0; }
static inline s32 native_options_word(s32 word) { return word; }
static inline void native_options_release_words(void) {}
static inline s32 native_options_adjust(s32 direction) { return 0; }
static inline s32 native_options_frame(void) { return 0; }
#else
MenuItem *native_options_items(s32 screen);
s32 native_options_word(s32 word);
void native_options_release_words(void);
s32 native_options_adjust(s32 direction);
s32 native_options_frame(void);
#endif
#endif
