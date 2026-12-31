#ifndef LAMBO_GUEST_NATIVE_OPTIONS_H
#define LAMBO_GUEST_NATIVE_OPTIONS_H
#include "menu_input.h"

/* Port screens follow the ROM's last screen id, 31. The ROM's title table has
 * words 72 to 108 for screens 0 to 36; screen 37 borrows the empty word 72. */
enum {
    NATIVE_SCREEN_OPTIONS = 4,
    NATIVE_SCREEN_FIRST = 32,
    NATIVE_SCREEN_COUNT = 6,
    ARCADE_SETUP_SCREEN = 37,
    WORD_SPARE = 72,
    WORD_TITLES = 72,
    WORD_TITLE_LAST = WORD_TITLES + 36,
};

static inline int native_options_screen(s32 screen) {
    return screen >= NATIVE_SCREEN_FIRST && screen < NATIVE_SCREEN_FIRST + NATIVE_SCREEN_COUNT;
}

/* The menu title word for a screen. ROM screens use 72 + screen; the ROM's
 * table ends with screen 36, so a port screen past that borrows word 72. */
static inline s32 native_options_title_word(s32 screen) {
    return WORD_TITLES + screen <= WORD_TITLE_LAST ? WORD_TITLES + screen : WORD_SPARE;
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
