#ifndef LAMBO_GUEST_PAK_STATE_H
#define LAMBO_GUEST_PAK_STATE_H

#include "types.h"

/* The Controller Pak and the save file on it, as the start of the game, the
 * menus and the Pak functions share them. Evidence: docs/save-code-source.md. */

/* The texts about the Pak, by number in menu_text. */
enum PakText {
    TEXT_NOT_SAVED = 0, NO_MESSAGE = 0,
    PAK_NONE = 1, PAK_DAMAGED = 2, TEXT_REPAIR = 3, REPAIR_FAILED = 4, TEXT_CHECK_FIRST = 5,
    TEXT_PAK_FOUND = 7, TEXT_PAGES_FREE = 8, TEXT_NOTE_NAME = 9, TEXT_PAGES = 10, TEXT_EMPTY = 11,
    TEXT_DELETE = 12, DELETE_FAILED = 13, TEXT_SURE = 14, PAK_REMOVED = 15, PAK_CHANGED = 16,
    TEXT_NOTES_AT_RISK = 17, PAK_NEEDS_PAGES = 19, TEXT_SPACE_NEEDED = 20, PAK_FULL = 21,
    TEXT_CREATE_FILE = 22, TEXT_LOAD = 23, RECORDS_NOT_SAVED = 24, RECORDS_BAD = 25, TEXT_NOT_LOADED = 26,
    RECORDS_SAVED = 27, TEXT_SAVE = 28, RUMBLE_PAK_FOUND = 29, REINSERT_PAK = 30, INSERT_RUMBLE_PAKS = 31,
    TEXT_INSERT_NOW = 32, NOT_A_PAK = 33,
};

/* Texts on the logo screen, or -1; four lines. */
#define pak_notice S16S(0x800986b0u)
#define NO_NOTICE (-1)

/* What the next search for the Pak does with its result: pak_search. */
enum { SEARCH_NONE = 0, SEARCH_REPORT = 1, SEARCH_CONTINUE = 2, SEARCH_ONLY = 3 };

/* pak_state: what the last look at the Pak found. */
enum { PAK_READY = 0, PAK_MISSING = -1, PAK_UNREADABLE = -2 };

/* The port with the Pak is pak_port; a Rumble Pak is noted for each port. */
#define rumble_pak ((s32 *)0x80110f08u)

/* The save file is a note with this name. It holds 7 pages of 256 bytes: the
 * records that the game keeps in RAM from saved_records on. */
#define save_note_name U32_AT(0x80088db0u)              /* four characters in the code of the Pak */
#define save_note_extension U32_AT(0x80088db4u)
#define COMPANY_CODE 0x3630                             /* "60" */
#define GAME_CODE 0x4e4c4345u                           /* "NLCE" */
#define SAVE_PAGES 7
#define PAGE_SHIFT 8
#define SAVED_WORDS 448
#define saved_words U32S(0x800a4160u)
#define default_saved_words U32S(0x80120ba0u)           /* from the shared assets */

/* The notes on the Pak, as the last search listed them. */
#define NOTES 16
#define NAME_LENGTH 16
#define EXTENSION_LENGTH 4
typedef struct {
    u8 shown_name[NAME_LENGTH + 1], shown_extension[EXTENSION_LENGTH + 1];
    u8 name[NAME_LENGTH + 1], extension[EXTENSION_LENGTH + 1];      /* in the Pak's characters */
    s32 size;
    u16 company;
    u32 game;
} Note;
_Static_assert(sizeof(Note) == 56, "Note stride");
_Static_assert(__builtin_offsetof(Note, name) == 0x16, "note name");
_Static_assert(__builtin_offsetof(Note, extension) == 0x27, "note extension");
_Static_assert(__builtin_offsetof(Note, company) == 0x30, "note company");
#define notes ((Note *)0x80111850u)

/* guest/pak_menu.c: loads the save file without asking, and answers a queued
 * load, save or create question for the port's automatic flow. */
void load_save_records(void);
s32 answer_automatic_prompt(void);

#endif
