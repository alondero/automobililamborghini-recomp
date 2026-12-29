#include "race_world.h"

/* Recovered USA Controller Pak menus, runtime 0x8004E098..0x8004FC60. The
 * buttons of the note list (screens 18 to 20) and of the messages in the menus
 * (screens 30 and 31), and the save, load and pak_search they start. The Pak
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

/* The question on a save_prompt screen, answered by the Yes and No buttons. */
enum { ASK_NOTHING = 0, ASK_DELETE = 1, ASK_REPAIR = 2, ASK_CREATE = 4, ASK_LOAD = 5, ASK_SAVE = 6 };

/* The pak_message shown, an index into the strings at 0x801E9EB0. */
enum {
    NO_MESSAGE = 0,
    PAK_NONE = 1, PAK_DAMAGED = 2, REPAIR_FAILED = 4, DELETE_FAILED = 13, PAK_REMOVED = 15, PAK_CHANGED = 16,
    PAK_NEEDS_PAGES = 19, PAK_FULL = 21, RECORDS_NOT_SAVED = 24, RECORDS_BAD = 25,
    RECORDS_SAVED = 27, RUMBLE_PAK_FOUND = 29, REINSERT_PAK = 30, INSERT_RUMBLE_PAKS = 31, NOT_A_PAK = 33,
};

/* What the next pak_search for the Pak does with its result. */
enum { SEARCH_NONE = 0, SEARCH_REPORT = 1, SEARCH_CONTINUE = 2, SEARCH_ONLY = 3 };

/* Ports count from 0; -1 is none. */
#define PORTS 4
#define rumble_pak(port) S32_AT(0x80110f08u + (u32)((s32)(port) * 4))

enum { PAK_READY = 0, PAK_MISSING = -1, PAK_UNREADABLE = -2 };
#define pak_result scratch_word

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
#define summed unsigned_index
#define SAVE_NAME U32_AT(0x80088db0u)
#define SAVE_EXTENSION U32_AT(0x80088db4u)
#define COMPANY_CODE 0x3630                         /* "60" */
#define GAME_CODE 0x4e4c4345u                       /* "NLCE" */

/* The notes on the Pak, listed by the last pak_search. */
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
#define PAGE_SHIFT 8
#define SAVE_PAGES 7

#define notice_line(line) S16_AT(0x800986b0u + (u32)((line) * 2))   /* messages of the logo screen */

#define OS_EVENT_SI 5
#define PAK_MESSAGES 0x80098278u
void osSetEventMesg_recomp(s32 event, u32 queue, s32 value);
void empty_scheduler_messages(void);                   /* gives the ports back to the controllers */
s32 scan_paks(s32 mode);
enum { SCAN_ALL = 0, SCAN_NEXT = 2 };
s32 repair_pak(void);                    /* repair */
s32 find_pak_note(u32 name, u32 extension, s32 company, u32 game, s32 plain_text);
s32 save_pak_file(u32 name, u32 extension, s32 company, u32 game, void *data, u32 size);
s32 load_pak_file(u32 name, u32 extension, s32 company, u32 game, void *data, u32 size);
s32 delete_pak_note(u32 name, u32 extension, s32 company, u32 game, s32 plain_text);

void find_save_file(void);
void find_controller_pak(void);
void save_records_and_leave(void);
s32 save_file_checksum(u16 *file);
s32 check_loaded_save_file(void);

static void take_ports(void) { osSetEventMesg_recomp(OS_EVENT_SI, PAK_MESSAGES, S32_AT(0x80112670u)); }

static void reach_save_port(void) {
    take_ports();
    pak_port = save_port;
}

/* The same step from the note list or from a pak_message in the menus. */
static void open_either(s32 from_notes, s32 from_menus) {
    change_screen(menu_screen < FIRST_MENU_MESSAGE ? from_notes : from_menus);
}
static void open_message(void) { open_either(SCREEN_NOTES_MESSAGE, SCREEN_MESSAGE); }
static void open_start(void) { open_either(SCREEN_NOTES, SCREEN_PLAYERS); }

static void ask(s32 question) {
    save_prompt = (s16)question;
    change_screen(SCREEN_PROMPT);
}

static void set_message(s32 text, s32 next_search) {
    pak_message = (s16)text;
    pak_search = (s16)next_search;
}

/* The note list: Done, Remove, and the two arrows. */
PAK void leave_note_list_button(void) {
    counter = 0;
    do {
        if (rumble_pak(counter) != 0) {
            notice_line(0) = RUMBLE_PAK_FOUND;
            notice_line(3) = -1;
            notice_line(2) = -1;
            notice_line(1) = -1;
            change_screen(LEAVE_FOR_LOGO);
            return;
        }
        ++counter;
    } while (counter < PORTS);
    change_screen(LEAVE_FOR_TITLE);
}

PAK void remove_note_button(void) {
    save_prompt = ASK_DELETE;
    change_screen(SCREEN_NOTES_PROMPT);
    menu_next_item = 0;
}

PAK void note_list_up_button(void) {
    --selected_note;
    if (selected_note < 0) selected_note = 0;
}

PAK void note_list_down_button(void) {
    ++selected_note;
    if (selected_note >= NOTES) selected_note = NOTES - 1;
}

/* Next Pak. */
PAK void next_pak_button(void) {
    reach_save_port();
    pak_state = scan_paks(SCAN_NEXT);
    save_port = (s16)pak_port;
    empty_scheduler_messages();
    switch (pak_state) {
    case PAK_READY:
        find_save_file();
        break;
    case PAK_MISSING:
        pak_message = PAK_NONE;
        change_screen(SCREEN_NOTES_MESSAGE);
        break;
    case PAK_UNREADABLE:
        pak_message = PAK_DAMAGED;
        change_screen(SCREEN_NOTES_MESSAGE);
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
    pak_result = load_pak_file(SAVE_NAME, SAVE_EXTENSION, COMPANY_CODE, GAME_CODE, &loaded, sizeof loaded);
    switch (pak_result) {
    case 0:
        if (check_loaded_save_file() == 0) {
            use_loaded_records();
            records_settled = 1;
            save_needed = 0;
            change_screen(SCREEN_PLAYERS);
        } else {
            pak_message = RECORDS_BAD;
            change_screen(SCREEN_MESSAGE);
        }
        break;
    case -1: case -2:
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        change_screen(SCREEN_MESSAGE);
        break;
    case -3:
        set_message(PAK_DAMAGED, SEARCH_REPORT);
        change_screen(SCREEN_MESSAGE);
        break;
    case -4: case -5:
        set_message(NO_MESSAGE, SEARCH_REPORT);
        find_controller_pak();
        if (pak_message == NO_MESSAGE) pak_message = PAK_DAMAGED;
        change_screen(SCREEN_MESSAGE);
        break;
    case -6:
        set_message(PAK_REMOVED, SEARCH_REPORT);
        change_screen(SCREEN_MESSAGE);
        break;
    }
    empty_scheduler_messages();
}

/* The chosen note is no longer there: is it still the same Pak? */
static void explain_missing_note(void) {
    pak_search = SEARCH_REPORT;
    pak_state = scan_paks(SCAN_ALL);
    switch (pak_state) {
    case PAK_READY: set_message(PAK_CHANGED, SEARCH_CONTINUE); break;
    case PAK_MISSING: pak_message = PAK_REMOVED; break;
    case PAK_UNREADABLE: pak_message = PAK_DAMAGED; break;
    default: return;
    }
    change_screen(SCREEN_NOTES_MESSAGE);
}

static void delete_note(void) {
    reach_save_port();
    const Note *const note = &notes[selected_note];
    pak_result = find_pak_note((u32)note->name, (u32)note->extension, note->company, note->game, 0);
    switch (pak_result) {
    case 1:
        pak_result = delete_pak_note((u32)note->name, (u32)note->extension, note->company, note->game, 0);
        if (pak_result == -1) {
            set_message(DELETE_FAILED, SEARCH_CONTINUE);
            change_screen(SCREEN_NOTES_MESSAGE);
        } else {
            change_screen(SCREEN_NOTES);
        }
        empty_scheduler_messages();
        find_save_file();
        break;
    case 0:
        explain_missing_note();
        break;
    case -1:
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        change_screen(SCREEN_NOTES_MESSAGE);
        break;
    case -2:
        set_message(PAK_DAMAGED, SEARCH_CONTINUE);
        change_screen(SCREEN_NOTES_MESSAGE);
        break;
    case -3:
        set_message(PAK_REMOVED, SEARCH_CONTINUE);
        change_screen(SCREEN_NOTES_MESSAGE);
        break;
    case -4:
        save_port = -1;
        pak_port = -1;
        pak_message = PAK_REMOVED;
        change_screen(SCREEN_NOTES_MESSAGE);
        break;
    }
    empty_scheduler_messages();
}

static void repair_searched_pak(void) {
    reach_save_port();
    pak_result = repair_pak();
    empty_scheduler_messages();
    switch (pak_result) {
    case 0:
        open_start();
        pak_state = PAK_READY;
        pak_message = NO_MESSAGE;
        find_save_file();
        return;
    case 1: set_message(PAK_REMOVED, SEARCH_CONTINUE); break;
    case 2: set_message(PAK_CHANGED, SEARCH_CONTINUE); break;
    case 4: pak_message = PAK_DAMAGED; break;
    case 10: pak_message = rumble_pak(save_port) != 0 ? NOT_A_PAK : REPAIR_FAILED; break;
    case 11: set_message(NOT_A_PAK, SEARCH_CONTINUE); break;
    }
    open_message();
}

/* The Yes button. */
PAK void pak_question_yes_button(void) {
    switch (save_prompt) {
    case ASK_DELETE: delete_note(); break;
    case ASK_REPAIR: repair_searched_pak(); break;
    case ASK_CREATE: case ASK_SAVE:
        save_needed = 1;
        save_records_and_leave();
        break;
    case ASK_LOAD: load_records(); break;
    }
    menu_next_item = 0;
    save_prompt = ASK_NOTHING;
}

/* The answer No. */
static void refuse(void) {
    switch (save_prompt) {
    case ASK_DELETE:
        save_prompt = ASK_NOTHING;
        change_screen(SCREEN_NOTES);
        break;
    case ASK_REPAIR:
        save_file_exists = 0;
        save_possible = 0;
        save_prompt = ASK_NOTHING;
        open_start();
        break;
    case ASK_LOAD:
        set_message(RECORDS_NOT_SAVED, SEARCH_NONE);
        save_prompt = ASK_NOTHING;
        change_screen(SCREEN_MESSAGE);
        break;
    default:
        save_file_exists = 0;
        save_possible = 0;
        save_declined = 1;
        /* fall through */
    case ASK_SAVE:
        save_prompt = ASK_NOTHING;
        change_screen(SCREEN_PLAYERS);
        break;
    }
}

/* After a message: offer to save or load, or go on to the menus. */
static void offer_records(s32 question_for_file) {
    if (save_possible != 0 && save_file_exists == 0 && save_declined == 0) ask(ASK_SAVE);
    else if (save_possible != 0 && save_file_exists != 0) ask(question_for_file);
    else change_screen(SCREEN_PLAYERS);
}

static void leave_message(void) {
    pak_message = NO_MESSAGE;
    if (menu_screen < FIRST_MENU_MESSAGE) {
        change_screen(SCREEN_NOTES);
    } else if (records_settled == 0) {
        offer_records(ASK_LOAD);
    } else if (save_needed == 0) {
        change_screen(SCREEN_PLAYERS);
    } else {
        find_save_file();
        if (pak_message == NO_MESSAGE) offer_records(ASK_SAVE);
    }
}

static void accept_changed_pak(void) {
    pak_search = SEARCH_CONTINUE;
    find_controller_pak();
    save_port = (s16)pak_port;
    find_save_file();
    if (pak_message != NO_MESSAGE) return;
    if (menu_screen < FIRST_MENU_MESSAGE) change_screen(SCREEN_NOTES);
    else if (save_possible == 0) change_screen(SCREEN_PLAYERS);
    else ask(save_file_exists == 0 || save_needed != 0 ? ASK_SAVE : ASK_LOAD);
}

static void accept_lost_pak(void) {
    pak_message = NO_MESSAGE;
    if (pak_state == PAK_READY && save_needed != 0 && save_port >= 0) {
        ask(ASK_SAVE);
    } else if (menu_screen < FIRST_MENU_MESSAGE) {
        save_port = -1;
        pak_port = -1;
        change_screen(SCREEN_NOTES);
    } else {
        change_screen(SCREEN_PLAYERS);
    }
}

/* The No button of a question and the OK button of a pak_message. */
PAK void pak_question_no_button(void) {
    if (save_prompt != ASK_NOTHING) {
        refuse();
    } else {
        switch (pak_message) {
        case PAK_DAMAGED:
            open_either(SCREEN_NOTES_PROMPT, SCREEN_PROMPT);
            save_prompt = ASK_REPAIR;
            pak_message = NO_MESSAGE;
            break;
        case REPAIR_FAILED:
            open_start();
            pak_message = NO_MESSAGE;
            save_prompt = ASK_NOTHING;
            break;
        case PAK_REMOVED: case NOT_A_PAK: accept_lost_pak(); break;
        case PAK_CHANGED: accept_changed_pak(); break;
        case RECORDS_NOT_SAVED:
            open_start();
            pak_message = NO_MESSAGE;
            break;
        case REINSERT_PAK:
            set_message(NO_MESSAGE, SEARCH_CONTINUE);
            find_controller_pak();
            if (pak_message != NO_MESSAGE || pak_state != PAK_READY) return;
            save_records_and_leave();
            break;
        case INSERT_RUMBLE_PAKS:
            pak_message = NO_MESSAGE;
            change_screen(LEAVE_FOR_RACE);
            break;
        default: leave_message(); break;
        }
    }
    menu_next_item = 0;
    if (pak_search != SEARCH_NONE) find_controller_pak();
}

/* Looks for the save file, and for room when there is none. */
PAK void find_save_file(void) {
    if (pak_state != PAK_READY) return;
    save_file_exists = 0;
    save_possible = 0;
    save_prompt = ASK_NOTHING;
    pak_message = NO_MESSAGE;
    reach_save_port();
    if (save_port < 0) {
        pak_search = SEARCH_CONTINUE;
        find_controller_pak();
        if (pak_message != NO_MESSAGE || pak_state != PAK_READY) return;
    }
    pak_result = find_pak_note(SAVE_NAME, SAVE_EXTENSION, COMPANY_CODE, GAME_CODE, 1);
    switch (pak_result) {
    case 1:
        ++save_possible;
        ++save_file_exists;
        break;
    case 0:
        if (pak_free_bytes >> PAGE_SHIFT < SAVE_PAGES) {
            pak_message = PAK_NEEDS_PAGES;
        } else if (pak_notes_used >= pak_notes_allowed) {
            pak_message = PAK_FULL;
        } else {
            ++save_possible;
            ++records_settled;
        }
        break;
    case -1: set_message(PAK_CHANGED, SEARCH_CONTINUE); break;
    case -2: set_message(PAK_DAMAGED, SEARCH_CONTINUE); break;
    case -3: case -4: set_message(PAK_REMOVED, SEARCH_CONTINUE); break;
    }
    if (pak_message != NO_MESSAGE) open_message();
    empty_scheduler_messages();
}

static void use_found_pak(void) {
    save_possible = 1;
    switch (pak_search) {
    case SEARCH_REPORT:
        pak_message = PAK_CHANGED;
        open_message();
        break;
    case SEARCH_CONTINUE:
        save_prompt = ASK_NOTHING;
        pak_message = NO_MESSAGE;
        find_save_file();
        if (pak_message != NO_MESSAGE && pak_message != PAK_CHANGED) {
            save_prompt = ASK_NOTHING;
            open_message();
            break;
        }
        pak_message = NO_MESSAGE;
        if (menu_screen < FIRST_MENU_MESSAGE) change_screen(SCREEN_NOTES);
        else ask(save_file_exists != 0 && save_needed == 0 ? ASK_LOAD : ASK_SAVE);
        break;
    }
}

/* Looks for a Pak, starting at the save port. */
PAK void find_controller_pak(void) {
    reach_save_port();
    if (pak_search == SEARCH_ONLY) {
        pak_state = scan_paks(SCAN_ALL);
        return;
    }
    pak_port = save_port - 1;               /* the scan starts at the port after it */
    if (pak_port < 0) pak_port = PORTS - 1;
    pak_state = scan_paks(SCAN_NEXT);
    if (pak_state == PAK_READY && pak_port >= 0 && save_port != pak_port) {
        pak_message = PAK_CHANGED;
        save_prompt = ASK_NOTHING;
        pak_search = SEARCH_NONE;
        change_screen(SCREEN_MESSAGE);
        empty_scheduler_messages();
        return;
    }
    switch (pak_state) {
    case PAK_READY: use_found_pak(); break;
    case PAK_MISSING:
        if (pak_search == SEARCH_REPORT) {
            set_message(PAK_REMOVED, SEARCH_CONTINUE);
            open_message();
        } else if (pak_search == SEARCH_CONTINUE) {
            if (save_port >= 0) {
                pak_message = PAK_REMOVED;
                open_message();
            } else {
                pak_message = NO_MESSAGE;
            }
        }
        break;
    case PAK_UNREADABLE:
        pak_message = PAK_DAMAGED;
        open_message();
        break;
    }
    pak_search = SEARCH_NONE;
    empty_scheduler_messages();
}

/* Finds a port to save to. False when a screen was opened instead. */
static s32 find_save_port(void) {
    if (save_port >= 0 && pak_state == PAK_READY) {
        pak_port = save_port;
        return 1;
    }
    pak_search = SEARCH_CONTINUE;
    find_controller_pak();
    if (pak_port < 0) {
        if (pak_state == PAK_MISSING) {     /* play on without saving */
            pak_state = PAK_READY;
            pak_message = NO_MESSAGE;
            change_screen(LEAVE_MENUS);
        } else if (pak_message != NO_MESSAGE || pak_state != PAK_READY) {
            change_screen(SCREEN_MESSAGE);
        } else {
            change_screen(LEAVE_MENUS);
        }
        return 0;
    }
    save_port = (s16)pak_port;
    if (pak_message == NO_MESSAGE && pak_state == PAK_READY) return 1;
    change_screen(SCREEN_MESSAGE);
    return 0;
}

static void write_records(void) {
    summed = (u16)save_file_checksum((u16 *)&records);
    records.checksum = summed;
    records.checksum_inverse = summed ^ 0xffff;
    take_ports();
    pak_result = save_pak_file(SAVE_NAME, SAVE_EXTENSION, COMPANY_CODE, GAME_CODE, &records, sizeof records);
    switch (pak_result) {
    case 0:
        save_file_exists = 1;
        records_settled = 1;
        save_needed = 0;
        set_message(RECORDS_SAVED, SEARCH_NONE);
        change_screen(SCREEN_MESSAGE);
        break;
    case -1: case -3:
        save_file_exists = 0;
        set_message(PAK_DAMAGED, SEARCH_REPORT);
        change_screen(SCREEN_MESSAGE);
        break;
    case -2: case -4:
        save_file_exists = 0;
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        change_screen(SCREEN_MESSAGE);
        break;
    case -5: case -6:
        save_file_exists = 0;
        pak_message = NO_MESSAGE;
        find_controller_pak();
        if (pak_message == NO_MESSAGE) pak_message = PAK_DAMAGED;
        change_screen(SCREEN_MESSAGE);
        break;
    case -7:
        set_message(REINSERT_PAK, SEARCH_CONTINUE);
        change_screen(SCREEN_MESSAGE);
        break;
    }
    empty_scheduler_messages();
}

/* Saves the records and leaves the menus, or explains why it cannot. */
PAK void save_records_and_leave(void) {
    save_prompt = ASK_NOTHING;
    pak_message = NO_MESSAGE;
    if (save_needed == 0 && records_settled == 0 && save_port < 0) {
        change_screen(LEAVE_MENUS);
        return;
    }
    if (save_port >= 0 && rumble_pak(save_port) != 0) {
        set_message(REINSERT_PAK, SEARCH_CONTINUE);
        change_screen(SCREEN_MESSAGE);
        return;
    }
    if (pak_port >= 0 && save_port >= 0 && save_port != pak_port) {
        pak_port = save_port;
        set_message(PAK_CHANGED, SEARCH_CONTINUE);
        change_screen(SCREEN_MESSAGE);
        save_needed = 1;
        return;
    }
    if (find_save_port()) write_records();
}

/* The checksum of a save file, with its own two fields at their empty values. */
PAK s32 save_file_checksum(u16 *file) {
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
PAK s32 check_loaded_save_file(void) {
    counter = 0;
    do {
        if (save_title[counter] != loaded.title[counter]) return 1;
        ++counter;
    } while (counter < 12);
    if (loaded.checksum != (loaded.checksum_inverse ^ 0xffff)) return 1;
    summed = (u16)save_file_checksum((u16 *)&loaded);
    return loaded.checksum != summed;
}
