#include "race_world.h"

/* Recovered USA Controller Pak menus, runtime 0x8004E098..0x8004FC60. The
 * buttons of the note list (screens 18 to 20) and of the messages in the menus
 * (screens 30 and 31), and the save, load and search they start. The Pak
 * itself is reached through guest/pak_files.c.
 * Evidence: docs/save-code-source.md. */

#define PAK __attribute__((noinline, section(".recomp_patch")))

/* Screens. A negative number leaves the menus for a game state. */
enum {
    LEAVE_FOR_LOGO = -1, LEAVE_FOR_TITLE = -3, LEAVE_MENUS = -5, LEAVE_FOR_RACE = -7,
    SCREEN_PLAYERS = 1,
    SCREEN_NOTES = 18, SCREEN_NOTES_PROMPT = 19, SCREEN_NOTES_MESSAGE = 20,
    FIRST_MENU_MESSAGE = 30, SCREEN_PROMPT = 30, SCREEN_MESSAGE = 31,
};
#define menu_screen S16_AT(0x80098560u)
#define next_item S16_AT(0x8009858eu)

/* The question on a prompt screen, answered by the Yes and No buttons. */
enum { ASK_NOTHING = 0, ASK_DELETE = 1, ASK_REPAIR = 2, ASK_CREATE = 4, ASK_LOAD = 5, ASK_SAVE = 6 };
#define prompt S16_AT(0x800985f2u)

/* The message shown, an index into the strings at 0x801E9EB0. */
enum {
    NO_MESSAGE = 0,
    PAK_NONE = 1, PAK_DAMAGED = 2, REPAIR_FAILED = 4, DELETE_FAILED = 13, PAK_REMOVED = 15, PAK_CHANGED = 16,
    PAK_NEEDS_PAGES = 19, PAK_FULL = 21, RECORDS_NOT_SAVED = 24, RECORDS_BAD = 25,
    RECORDS_SAVED = 27, RUMBLE_PAK_FOUND = 29, REINSERT_PAK = 30, INSERT_RUMBLE_PAKS = 31, NOT_A_PAK = 33,
};
#define message S16_AT(0x800985f4u)

/* What the next search for the Pak does with its result. */
enum { SEARCH_NONE = 0, SEARCH_REPORT = 1, SEARCH_CONTINUE = 2, SEARCH_ONLY = 3 };
#define search S16_AT(0x800985f6u)

/* Ports count from 0; -1 is none. */
#define save_port S16_AT(0x800985f8u)       /* holds the Pak with the save file */
#define pak_port S32_AT(0x80110f48u)        /* last one reached */
#define PORTS 4
#define rumble_pak(port) S32_AT(0x80110f08u + (u32)((s32)(port) * 4))

enum { PAK_READY = 0, PAK_MISSING = -1, PAK_UNREADABLE = -2 };
#define pak_state S32_AT(0x800a3a2cu)
#define pak_result scratch_word

#define save_possible S16_AT(0x800a3a50u)   /* a Pak can take the records */
#define save_declined S16_AT(0x800a3a52u)
#define file_exists S16_AT(0x800a3a54u)
#define records_settled S16_AT(0x800a3a56u) /* loaded, saved, or nothing to load */
#define save_needed S16_AT(0x800a3a58u)

/* The save file. */
#define RECORD_HALVES 896
#define FIRST_SUMMED_HALF 2
typedef struct {
    u8 title[12];
    u16 checksum, checksum_inverse;
    u8 data[RECORD_HALVES * 2 - 16];
} SaveFile;
_Static_assert(sizeof(SaveFile) == 1792, "save file size");
#define loaded (*(SaveFile *)0x800a3a60u)
#define records (*(SaveFile *)0x800a4160u)
#define save_title ((const u8 *)0x80089b20u)        /* "TITUS LAM64" */
#define summed U16_AT(0x80098696u)
#define SAVE_NAME U32_AT(0x80088db0u)
#define SAVE_EXTENSION U32_AT(0x80088db4u)
#define COMPANY_CODE 0x3630                         /* "60" */
#define GAME_CODE 0x4e4c4345u                       /* "NLCE" */

/* The notes on the Pak, listed by the last search. */
#define NOTES 16
typedef struct {
    u8 shown_name[17], shown_extension[5];
    u8 name[17], extension[5];                      /* in the Pak's characters */
    s32 size;
    u16 company;
    u32 game;
} Note;
_Static_assert(sizeof(Note) == 56, "Note stride");
_Static_assert(__builtin_offsetof(Note, name) == 0x16, "note name");
_Static_assert(__builtin_offsetof(Note, company) == 0x30, "note company");
#define notes ((const Note *)0x80111850u)
#define note_cursor S16_AT(0x800985f0u)
#define notes_allowed S32_AT(0x80111044u)
#define notes_used S32_AT(0x80111048u)
#define free_bytes S32_AT(0x8011104cu)
#define PAGE_SHIFT 8
#define SAVE_PAGES 7

#define notice_line(line) S16_AT(0x800986b0u + (u32)((line) * 2))   /* messages of the logo screen */

#define OS_EVENT_SI 5
#define PAK_MESSAGES 0x80098278u
void osSetEventMesg_recomp(s32 event, u32 queue, s32 value);
void func_8000A520(void);                   /* gives the ports back to the controllers */
void func_800383A8(s32 screen);
s32 func_80069710(s32 mode);
enum { SCAN_ALL = 0, SCAN_NEXT = 2 };
s32 func_80069E7C(void);                    /* repair */
s32 func_8006A0D4(u32 name, u32 extension, s32 company, u32 game, s32 plain_text);
s32 func_8006A22C(u32 name, u32 extension, s32 company, u32 game, void *data, u32 size);
s32 func_8006A4BC(u32 name, u32 extension, s32 company, u32 game, void *data, u32 size);
s32 func_8006A684(u32 name, u32 extension, s32 company, u32 game, s32 plain_text);

void func_8004FBDC(void);
void func_8004FE54(void);
void func_80050274(void);
s32 func_800506C8(u16 *file);
s32 func_80050778(void);

static void take_ports(void) { osSetEventMesg_recomp(OS_EVENT_SI, PAK_MESSAGES, S32_AT(0x80112670u)); }

static void reach_save_port(void) {
    take_ports();
    pak_port = save_port;
}

/* The same step from the note list or from a message in the menus. */
static void open_either(s32 from_notes, s32 from_menus) {
    func_800383A8(menu_screen < FIRST_MENU_MESSAGE ? from_notes : from_menus);
}
static void open_message(void) { open_either(SCREEN_NOTES_MESSAGE, SCREEN_MESSAGE); }
static void open_start(void) { open_either(SCREEN_NOTES, SCREEN_PLAYERS); }

static void ask(s32 question) {
    prompt = (s16)question;
    func_800383A8(SCREEN_PROMPT);
}

static void set_message(s32 text, s32 next_search) {
    message = (s16)text;
    search = (s16)next_search;
}

/* The note list: Done, Remove, and the two arrows. */
PAK void func_8004EC98(void) {
    counter = 0;
    do {
        if (rumble_pak(counter) != 0) {
            notice_line(0) = RUMBLE_PAK_FOUND;
            notice_line(3) = -1;
            notice_line(2) = -1;
            notice_line(1) = -1;
            func_800383A8(LEAVE_FOR_LOGO);
            return;
        }
        ++counter;
    } while (counter < PORTS);
    func_800383A8(LEAVE_FOR_TITLE);
}

PAK void func_8004EE54(void) {
    prompt = ASK_DELETE;
    func_800383A8(SCREEN_NOTES_PROMPT);
    next_item = 0;
}

PAK void func_8004EE90(void) {
    --note_cursor;
    if (note_cursor < 0) note_cursor = 0;
}

PAK void func_8004EEC8(void) {
    ++note_cursor;
    if (note_cursor >= NOTES) note_cursor = NOTES - 1;
}

/* Next Pak. */
PAK void func_8004ED64(void) {
    reach_save_port();
    pak_state = func_80069710(SCAN_NEXT);
    save_port = (s16)pak_port;
    func_8000A520();
    switch (pak_state) {
    case PAK_READY:
        func_8004FBDC();
        break;
    case PAK_MISSING:
        message = PAK_NONE;
        func_800383A8(SCREEN_NOTES_MESSAGE);
        break;
    case PAK_UNREADABLE:
        message = PAK_DAMAGED;
        func_800383A8(SCREEN_NOTES_MESSAGE);
        break;
    }
}

/* Volatile, so the compiler does not call a memcpy the guest does not have. */
static void use_loaded_records(void) {
    const volatile u32 *const from = (const volatile u32 *)&loaded;
    volatile u32 *const to = (volatile u32 *)&records;
    for (u32 i = 0; i < sizeof(SaveFile) / 4; ++i) to[i] = from[i];
}

static void load_records(void) {
    reach_save_port();
    pak_result = func_8006A4BC(SAVE_NAME, SAVE_EXTENSION, COMPANY_CODE, GAME_CODE, &loaded, sizeof loaded);
    switch (pak_result) {
    case 0:
        if (func_80050778() == 0) {
            use_loaded_records();
            records_settled = 1;
            save_needed = 0;
            func_800383A8(SCREEN_PLAYERS);
        } else {
            message = RECORDS_BAD;
            func_800383A8(SCREEN_MESSAGE);
        }
        break;
    case -1: case -2:
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        func_800383A8(SCREEN_MESSAGE);
        break;
    case -3:
        set_message(PAK_DAMAGED, SEARCH_REPORT);
        func_800383A8(SCREEN_MESSAGE);
        break;
    case -4: case -5:
        set_message(NO_MESSAGE, SEARCH_REPORT);
        func_8004FE54();
        if (message == NO_MESSAGE) message = PAK_DAMAGED;
        func_800383A8(SCREEN_MESSAGE);
        break;
    case -6:
        set_message(PAK_REMOVED, SEARCH_REPORT);
        func_800383A8(SCREEN_MESSAGE);
        break;
    }
    func_8000A520();
}

/* The chosen note is no longer there: is it still the same Pak? */
static void explain_missing_note(void) {
    search = SEARCH_REPORT;
    pak_state = func_80069710(SCAN_ALL);
    switch (pak_state) {
    case PAK_READY: set_message(PAK_CHANGED, SEARCH_CONTINUE); break;
    case PAK_MISSING: message = PAK_REMOVED; break;
    case PAK_UNREADABLE: message = PAK_DAMAGED; break;
    default: return;
    }
    func_800383A8(SCREEN_NOTES_MESSAGE);
}

static void delete_note(void) {
    reach_save_port();
    const Note *const note = &notes[note_cursor];
    pak_result = func_8006A0D4((u32)note->name, (u32)note->extension, note->company, note->game, 0);
    switch (pak_result) {
    case 1:
        pak_result = func_8006A684((u32)note->name, (u32)note->extension, note->company, note->game, 0);
        if (pak_result == -1) {
            set_message(DELETE_FAILED, SEARCH_CONTINUE);
            func_800383A8(SCREEN_NOTES_MESSAGE);
        } else {
            func_800383A8(SCREEN_NOTES);
        }
        func_8000A520();
        func_8004FBDC();
        break;
    case 0:
        explain_missing_note();
        break;
    case -1:
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        func_800383A8(SCREEN_NOTES_MESSAGE);
        break;
    case -2:
        set_message(PAK_DAMAGED, SEARCH_CONTINUE);
        func_800383A8(SCREEN_NOTES_MESSAGE);
        break;
    case -3:
        set_message(PAK_REMOVED, SEARCH_CONTINUE);
        func_800383A8(SCREEN_NOTES_MESSAGE);
        break;
    case -4:
        save_port = -1;
        pak_port = -1;
        message = PAK_REMOVED;
        func_800383A8(SCREEN_NOTES_MESSAGE);
        break;
    }
    func_8000A520();
}

static void repair_pak(void) {
    reach_save_port();
    pak_result = func_80069E7C();
    func_8000A520();
    switch (pak_result) {
    case 0:
        open_start();
        pak_state = PAK_READY;
        message = NO_MESSAGE;
        func_8004FBDC();
        return;
    case 1: set_message(PAK_REMOVED, SEARCH_CONTINUE); break;
    case 2: set_message(PAK_CHANGED, SEARCH_CONTINUE); break;
    case 4: message = PAK_DAMAGED; break;
    case 10: message = rumble_pak(save_port) != 0 ? NOT_A_PAK : REPAIR_FAILED; break;
    case 11: set_message(NOT_A_PAK, SEARCH_CONTINUE); break;
    }
    open_message();
}

/* The Yes button. */
PAK void func_8004EF0C(void) {
    switch (prompt) {
    case ASK_DELETE: delete_note(); break;
    case ASK_REPAIR: repair_pak(); break;
    case ASK_CREATE: case ASK_SAVE:
        save_needed = 1;
        func_80050274();
        break;
    case ASK_LOAD: load_records(); break;
    }
    next_item = 0;
    prompt = ASK_NOTHING;
}

/* The answer No. */
static void refuse(void) {
    switch (prompt) {
    case ASK_DELETE:
        prompt = ASK_NOTHING;
        func_800383A8(SCREEN_NOTES);
        break;
    case ASK_REPAIR:
        file_exists = 0;
        save_possible = 0;
        prompt = ASK_NOTHING;
        open_start();
        break;
    case ASK_LOAD:
        set_message(RECORDS_NOT_SAVED, SEARCH_NONE);
        prompt = ASK_NOTHING;
        func_800383A8(SCREEN_MESSAGE);
        break;
    default:
        file_exists = 0;
        save_possible = 0;
        save_declined = 1;
        /* fall through */
    case ASK_SAVE:
        prompt = ASK_NOTHING;
        func_800383A8(SCREEN_PLAYERS);
        break;
    }
}

/* After a message: offer to save or load, or go on to the menus. */
static void offer_records(s32 question_for_file) {
    if (save_possible != 0 && file_exists == 0 && save_declined == 0) ask(ASK_SAVE);
    else if (save_possible != 0 && file_exists != 0) ask(question_for_file);
    else func_800383A8(SCREEN_PLAYERS);
}

static void leave_message(void) {
    message = NO_MESSAGE;
    if (menu_screen < FIRST_MENU_MESSAGE) {
        func_800383A8(SCREEN_NOTES);
    } else if (records_settled == 0) {
        offer_records(ASK_LOAD);
    } else if (save_needed == 0) {
        func_800383A8(SCREEN_PLAYERS);
    } else {
        func_8004FBDC();
        if (message == NO_MESSAGE) offer_records(ASK_SAVE);
    }
}

static void accept_changed_pak(void) {
    search = SEARCH_CONTINUE;
    func_8004FE54();
    save_port = (s16)pak_port;
    func_8004FBDC();
    if (message != NO_MESSAGE) return;
    if (menu_screen < FIRST_MENU_MESSAGE) func_800383A8(SCREEN_NOTES);
    else if (save_possible == 0) func_800383A8(SCREEN_PLAYERS);
    else ask(file_exists == 0 || save_needed != 0 ? ASK_SAVE : ASK_LOAD);
}

static void accept_lost_pak(void) {
    message = NO_MESSAGE;
    if (pak_state == PAK_READY && save_needed != 0 && save_port >= 0) {
        ask(ASK_SAVE);
    } else if (menu_screen < FIRST_MENU_MESSAGE) {
        save_port = -1;
        pak_port = -1;
        func_800383A8(SCREEN_NOTES);
    } else {
        func_800383A8(SCREEN_PLAYERS);
    }
}

/* The No button of a question and the OK button of a message. */
PAK void func_8004F5F0(void) {
    if (prompt != ASK_NOTHING) {
        refuse();
    } else {
        switch (message) {
        case PAK_DAMAGED:
            open_either(SCREEN_NOTES_PROMPT, SCREEN_PROMPT);
            prompt = ASK_REPAIR;
            message = NO_MESSAGE;
            break;
        case REPAIR_FAILED:
            open_start();
            message = NO_MESSAGE;
            prompt = ASK_NOTHING;
            break;
        case PAK_REMOVED: case NOT_A_PAK: accept_lost_pak(); break;
        case PAK_CHANGED: accept_changed_pak(); break;
        case RECORDS_NOT_SAVED:
            open_start();
            message = NO_MESSAGE;
            break;
        case REINSERT_PAK:
            set_message(NO_MESSAGE, SEARCH_CONTINUE);
            func_8004FE54();
            if (message != NO_MESSAGE || pak_state != PAK_READY) return;
            func_80050274();
            break;
        case INSERT_RUMBLE_PAKS:
            message = NO_MESSAGE;
            func_800383A8(LEAVE_FOR_RACE);
            break;
        default: leave_message(); break;
        }
    }
    next_item = 0;
    if (search != SEARCH_NONE) func_8004FE54();
}

/* Looks for the save file, and for room when there is none. */
PAK void func_8004FBDC(void) {
    if (pak_state != PAK_READY) return;
    file_exists = 0;
    save_possible = 0;
    prompt = ASK_NOTHING;
    message = NO_MESSAGE;
    reach_save_port();
    if (save_port < 0) {
        search = SEARCH_CONTINUE;
        func_8004FE54();
        if (message != NO_MESSAGE || pak_state != PAK_READY) return;
    }
    pak_result = func_8006A0D4(SAVE_NAME, SAVE_EXTENSION, COMPANY_CODE, GAME_CODE, 1);
    switch (pak_result) {
    case 1:
        ++save_possible;
        ++file_exists;
        break;
    case 0:
        if (free_bytes >> PAGE_SHIFT < SAVE_PAGES) {
            message = PAK_NEEDS_PAGES;
        } else if (notes_used >= notes_allowed) {
            message = PAK_FULL;
        } else {
            ++save_possible;
            ++records_settled;
        }
        break;
    case -1: set_message(PAK_CHANGED, SEARCH_CONTINUE); break;
    case -2: set_message(PAK_DAMAGED, SEARCH_CONTINUE); break;
    case -3: case -4: set_message(PAK_REMOVED, SEARCH_CONTINUE); break;
    }
    if (message != NO_MESSAGE) open_message();
    func_8000A520();
}

static void use_found_pak(void) {
    save_possible = 1;
    switch (search) {
    case SEARCH_REPORT:
        message = PAK_CHANGED;
        open_message();
        break;
    case SEARCH_CONTINUE:
        prompt = ASK_NOTHING;
        message = NO_MESSAGE;
        func_8004FBDC();
        if (message != NO_MESSAGE && message != PAK_CHANGED) {
            prompt = ASK_NOTHING;
            open_message();
            break;
        }
        message = NO_MESSAGE;
        if (menu_screen < FIRST_MENU_MESSAGE) func_800383A8(SCREEN_NOTES);
        else ask(file_exists != 0 && save_needed == 0 ? ASK_LOAD : ASK_SAVE);
        break;
    }
}

/* Looks for a Pak, starting at the save port. */
PAK void func_8004FE54(void) {
    reach_save_port();
    if (search == SEARCH_ONLY) {
        pak_state = func_80069710(SCAN_ALL);
        return;
    }
    pak_port = save_port - 1;               /* the scan starts at the port after it */
    if (pak_port < 0) pak_port = PORTS - 1;
    pak_state = func_80069710(SCAN_NEXT);
    if (pak_state == PAK_READY && pak_port >= 0 && save_port != pak_port) {
        message = PAK_CHANGED;
        prompt = ASK_NOTHING;
        search = SEARCH_NONE;
        func_800383A8(SCREEN_MESSAGE);
        func_8000A520();
        return;
    }
    switch (pak_state) {
    case PAK_READY: use_found_pak(); break;
    case PAK_MISSING:
        if (search == SEARCH_REPORT) {
            set_message(PAK_REMOVED, SEARCH_CONTINUE);
            open_message();
        } else if (search == SEARCH_CONTINUE) {
            if (save_port >= 0) {
                message = PAK_REMOVED;
                open_message();
            } else {
                message = NO_MESSAGE;
            }
        }
        break;
    case PAK_UNREADABLE:
        message = PAK_DAMAGED;
        open_message();
        break;
    }
    search = SEARCH_NONE;
    func_8000A520();
}

/* Finds a port to save to. False when a screen was opened instead. */
static s32 find_save_port(void) {
    if (save_port >= 0 && pak_state == PAK_READY) {
        pak_port = save_port;
        return 1;
    }
    search = SEARCH_CONTINUE;
    func_8004FE54();
    if (pak_port < 0) {
        if (pak_state == PAK_MISSING) {     /* play on without saving */
            pak_state = PAK_READY;
            message = NO_MESSAGE;
            func_800383A8(LEAVE_MENUS);
        } else if (message != NO_MESSAGE || pak_state != PAK_READY) {
            func_800383A8(SCREEN_MESSAGE);
        } else {
            func_800383A8(LEAVE_MENUS);
        }
        return 0;
    }
    save_port = (s16)pak_port;
    if (message == NO_MESSAGE && pak_state == PAK_READY) return 1;
    func_800383A8(SCREEN_MESSAGE);
    return 0;
}

static void write_records(void) {
    summed = (u16)func_800506C8((u16 *)&records);
    records.checksum = summed;
    records.checksum_inverse = summed ^ 0xffff;
    take_ports();
    pak_result = func_8006A22C(SAVE_NAME, SAVE_EXTENSION, COMPANY_CODE, GAME_CODE, &records, sizeof records);
    switch (pak_result) {
    case 0:
        file_exists = 1;
        records_settled = 1;
        save_needed = 0;
        set_message(RECORDS_SAVED, SEARCH_NONE);
        func_800383A8(SCREEN_MESSAGE);
        break;
    case -1: case -3:
        file_exists = 0;
        set_message(PAK_DAMAGED, SEARCH_REPORT);
        func_800383A8(SCREEN_MESSAGE);
        break;
    case -2: case -4:
        file_exists = 0;
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        func_800383A8(SCREEN_MESSAGE);
        break;
    case -5: case -6:
        file_exists = 0;
        message = NO_MESSAGE;
        func_8004FE54();
        if (message == NO_MESSAGE) message = PAK_DAMAGED;
        func_800383A8(SCREEN_MESSAGE);
        break;
    case -7:
        set_message(REINSERT_PAK, SEARCH_CONTINUE);
        func_800383A8(SCREEN_MESSAGE);
        break;
    }
    func_8000A520();
}

/* Saves the records and leaves the menus, or explains why it cannot. */
PAK void func_80050274(void) {
    prompt = ASK_NOTHING;
    message = NO_MESSAGE;
    if (save_needed == 0 && records_settled == 0 && save_port < 0) {
        func_800383A8(LEAVE_MENUS);
        return;
    }
    if (save_port >= 0 && rumble_pak(save_port) != 0) {
        set_message(REINSERT_PAK, SEARCH_CONTINUE);
        func_800383A8(SCREEN_MESSAGE);
        return;
    }
    if (pak_port >= 0 && save_port >= 0 && save_port != pak_port) {
        pak_port = save_port;
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        func_800383A8(SCREEN_MESSAGE);
        save_needed = 1;
        return;
    }
    if (find_save_port()) write_records();
}

/* The checksum of a save file, with its own two fields at their empty values. */
PAK s32 func_800506C8(u16 *file) {
    SaveFile *const save = (SaveFile *)file;
    const u16 checksum = save->checksum, inverse = save->checksum_inverse;
    u16 sum = 0x4321;
    save->checksum = 0;
    save->checksum_inverse = 0xffff;
    counter = FIRST_SUMMED_HALF;
    do {
        sum = (u16)(file[counter] + (sum ^ file[counter]));
        ++counter;
    } while (counter < RECORD_HALVES);
    save->checksum = checksum;
    save->checksum_inverse = inverse;
    return sum;
}

/* Checks the file just loaded; 0 when it is good. */
PAK s32 func_80050778(void) {
    counter = 0;
    do {
        if (save_title[counter] != loaded.title[counter]) return 1;
        ++counter;
    } while (counter < 12);
    if (loaded.checksum != (loaded.checksum_inverse ^ 0xffff)) return 1;
    summed = (u16)func_800506C8((u16 *)&loaded);
    return loaded.checksum != summed;
}
