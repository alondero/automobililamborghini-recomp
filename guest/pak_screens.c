#include "menu_input.h"
#include "display_list.h"

/* Recovered USA Controller Pak screens, runtime 0x8004D0C0..0x8004D1E8 and
 * 0x8004D1E8..0x8004E098 (ROM 0x4DCC0..0x4EC98). They list the notes of a
 * pak and show its questions and errors; func_80042270 draws the buttons.
 * Evidence and contracts: docs/menu-code-source.md. */

/* The messages of this menu, in the order of their table. */
enum {
    TEXT_NOT_SAVED = 0, TEXT_NO_PAK = 1, TEXT_DAMAGED = 2, TEXT_REPAIR = 3, TEXT_CHECK_FIRST = 5,
    TEXT_PAK_FOUND = 7, TEXT_PAGES_FREE = 8, TEXT_NOTE_NAME = 9, TEXT_PAGES = 10, TEXT_EMPTY = 11,
    TEXT_DELETE = 12, TEXT_SURE = 14, TEXT_NOTES_AT_RISK = 17, TEXT_FULL = 19, TEXT_SPACE_NEEDED = 20,
    TEXT_FULL_AGAIN = 21, TEXT_CREATE_FILE = 22, TEXT_LOAD = 23, TEXT_BAD_DATA = 25, TEXT_NOT_LOADED = 26,
    TEXT_SAVE = 28, TEXT_USE_RUMBLE = 31, TEXT_INSERT_NOW = 32,
};
#define pak_text(message) S32_AT(0x801e9eb0u + (u32)(message) * 4u)
#define TEXT_NO_SIZE ((s32)0x8008e370u)         /* "." */
#define text_buffer ((u8 *)0x801797e0u)
#define TEXT_BUFFER ((s32)0x801797e0u)

/* The question to show, 0 for none. */
#define pak_question S16_AT(0x800985f2u)
enum { ASK_DELETE = 1, ASK_REPAIR = 2, ASK_CREATE = 4, ASK_LOAD = 5, ASK_SAVE = 6 };
#define pak_message S16_AT(0x800985f4u)         /* number of a message, 0 for none */

/* A note of the pak that was read last. Both strings end with 0; their full
 * room is not known. The screen counts pages of 256 bytes. */
typedef struct {
    u8 name[17], extension[27];
    u32 size;
    u8 unknown_30[8];
} PakNote;
_Static_assert(sizeof(PakNote) == 0x38, "PakNote stride");
#define pak_notes ((const PakNote *)0x80111850u)
#define pak_port S32_AT(0x80110f48u)            /* negative for none */
#define pak_note_count S32_AT(0x80111048u)
#define pak_free_bytes S32_AT(0x8011104cu)
#define pak_state S32_AT(0x800a3a2cu)
#define PAK_DAMAGED (-2)
#define NOTES 16
#define NOTES_SHOWN 7
#define NOTE_SPACING 11

#define selected_note S16_AT(0x800985f0u)       /* the first one shown */
#define remove_button S16_AT(0x801ea1c2u)       /* 0 shows the item, -1 dims it */
#define last_note D_80098730
#define note_top S16_AT(0x8009873eu)
#define from_character D_80098730

#define SCREEN_PAK_NOTES 18
#define SCREEN_PAK_START 20
#define SCREEN_PAK_QUESTION 30
#define SCREEN_PAK_MESSAGE 31
#define MIDDLE 160

#define light_vector S16S(0x800a3a08u)

s32 func_800486D8(void);                                        /* panel frame and title */
void func_80049024(s32 left, s32 top, s32 right, s32 bottom);   /* plain area */
void func_80049894(s32 left, s32 top, s32 right, s32 bottom);   /* sunken area */
void func_8004D468(s32 text, s32 x, s32 y, s32 centered);       /* small font */
void func_80038498(void);
void func_80008E08(u32 rom, u32 target, u32 size);

/* Loads the menu data without the scene and opens the first pak screen. */
__attribute__((noinline, section(".recomp_patch")))
void func_8004DCC0(void) {
    func_80038498();
    func_80008E08(0x00149610u, 0x801e9eb0u, 0xfb70u);
    S16_AT(0x800a2d08u) = 0;
    S16_AT(0x800a2d04u) = 16;
    S16_AT(0x800a2d06u) = 15;
    for (s32 i = 3; i >= 0; --i) light_vector[i] = 1;
    menu_state.typing = 0;
    menu_state.screen_delta = 0;
    menu_state.highlight_delta = 0;
    menu_state.highlight = 0;
    menu_state.transition = 0;
    menu_state.next_item = 0;
    menu_state.history_depth = 0;
    menu_state.screen = 0;
    menu_state.next_screen = pak_message == 0 ? SCREEN_PAK_NOTES : SCREEN_PAK_START;
    func_8003CD84();
}

static void write_centered(s32 text, s32 y) { func_8004D468(text, MIDDLE, y, 1); }
static void write_at(s32 text, s32 x, s32 y) { func_8004D468(text, x, y, 0); }

static void begin_text(void) { draw_command(0x06000000u, 0x80167090u); }     /* loads the small font */

/* The two marks beside the selected note. */
static void draw_note_marks(void) {
    pipe_sync();
    draw_command(0xba001301u, 0);               /* no perspective */
    set_render_mode(0x0c193048u);
    set_combine(0xfffcf238u);
    set_palette_mode(0x8000u);
    load_palette(0, 0x801f5918u);
    draw_command(0xfd500000u, 0x801f5890u);     /* 32 by 8, 16 colours */
    draw_command(0xf5500000u, 0x0700c050u);
    load_sync();
    draw_command(0xf3000000u, 0x0703f400u);
    pipe_sync();
    draw_command(0xf5400400u, 0x0000c050u);
    draw_command(0xf2000000u, 0x0007c01cu);
    draw_command(0xbb000001u, 0xffffffffu);
    draw_command(0xe40ac160u, 0x00084140u);     /* 33,80 to 43,88 */
    draw_command(0xb4000000u, 0);
    draw_command(0xb3000000u, 0x04000400u);
    draw_command(0xe4478160u, 0x00450140u);     /* 276,80 to 286,88 from column 10 */
    draw_command(0xb4000000u, 0x01400000u);
    draw_command(0xb3000000u, 0x04000400u);
}

static void draw_note(void) {
    func_8004DB08(counter + 1, 3, 1);
    func_8004D468(TEXT_BUFFER, 50, note_top, 1);
    if (counter < pak_note_count) {
        write_at((s32)pak_notes[counter].name, 64, note_top);
        write_at((s32)pak_notes[counter].extension, 210, note_top);
        func_8004DB08((s32)(pak_notes[counter].size >> 8), 4, 1);
        write_at(TEXT_BUFFER, 242, note_top);
    } else {
        write_at(pak_text(TEXT_EMPTY), 64, note_top);
        write_at(TEXT_NO_SIZE, 242, note_top);
    }
}

static void draw_notes(void) {
    draw_note_marks();
    begin_text();
    remove_button = selected_note < pak_note_count ? 0 : -1;
    func_8004D468(pak_text(TEXT_PAK_FOUND), 150, 51, 1);
    func_8004DB08(pak_port + 1, 1, 0);
    write_at(TEXT_BUFFER, 253, 51);
    func_8004D468(pak_text(TEXT_NOTE_NAME), 128, 67, 1);
    write_at(pak_text(TEXT_PAGES), 232, 67);

    last_note = (s16)(selected_note + NOTES_SHOWN);
    if (last_note > NOTES) last_note = NOTES;
    note_top = 80;
    for (counter = selected_note; counter < last_note; ++counter) {
        draw_note();
        note_top += NOTE_SPACING;
    }
    write_at(pak_text(TEXT_PAGES_FREE), 64, 164);
    func_8004DB08(pak_free_bytes >> 8, 5, 1);
    write_at(TEXT_BUFFER, 210, 164);
}

static void draw_no_pak(void) {
    begin_text();
    remove_button = -1;
    if (pak_state == PAK_DAMAGED) {
        write_centered(pak_text(TEXT_DAMAGED), 100);
        write_centered(pak_text(TEXT_NOT_SAVED), 120);
    } else {
        write_centered(pak_text(TEXT_NO_PAK), 100);
    }
}

/* Asks about "NAME.EXTENSION". Both copies include the terminator. */
static void ask_delete(void) {
    u8 character;
    write_centered(pak_text(TEXT_DELETE), 80);
    counter = 0;
    do {
        character = pak_notes[selected_note].name[counter];
        text_buffer[counter] = character;
        ++counter;
    } while (character != 0);
    --counter;
    text_buffer[counter] = '.';
    ++counter;
    from_character = 0;
    do {
        character = pak_notes[selected_note].extension[from_character];
        text_buffer[counter] = character;
        ++counter;
        ++from_character;
    } while (character != 0);
    write_centered(TEXT_BUFFER, 110);
    write_centered(pak_text(TEXT_SURE), 150);
}

static void draw_message(void) {
    switch (pak_message) {
    case TEXT_USE_RUMBLE:
        write_centered(pak_text(pak_message), 100);
        write_centered(pak_text(TEXT_INSERT_NOW), 120);
        return;
    case TEXT_BAD_DATA:
        write_centered(pak_text(pak_message), 100);
        write_centered(pak_text(TEXT_NOT_LOADED), 120);
        return;
    case TEXT_FULL:
    case TEXT_FULL_AGAIN:
        write_centered(pak_text(TEXT_SPACE_NEEDED), 145);
        /* fallthrough */
    case TEXT_DAMAGED:
        write_centered(pak_text(TEXT_NOT_SAVED), 120);
        break;
    default: break;
    }
    write_centered(pak_text(pak_message), 100);
}

static void draw_question(void) {
    begin_text();
    remove_button = -1;
    switch (pak_question) {
    case ASK_DELETE: ask_delete(); break;
    case ASK_REPAIR:
        write_centered(pak_text(TEXT_REPAIR), 100);
        write_centered(pak_text(TEXT_NOTES_AT_RISK), 120);
        write_centered(pak_text(TEXT_CHECK_FIRST), 140);
        break;
    case ASK_CREATE: write_centered(pak_text(TEXT_CREATE_FILE), 100); break;
    case ASK_LOAD: write_centered(pak_text(TEXT_LOAD), 100); break;
    case ASK_SAVE: write_centered(pak_text(TEXT_SAVE), 100); break;
    default: draw_message(); break;
    }
}

/* One frame of the pak screens. The text waits until the panel is in place. */
__attribute__((noinline, section(".recomp_patch")))
void func_8004DDE8(void) {
    func_800486D8();
    const s32 screen = menu_state.screen;
    if (screen == SCREEN_PAK_QUESTION || screen == SCREEN_PAK_MESSAGE) {
        func_80049894(8, 30, -8, -40);
        func_80049024(8, 106, -8, -5);
    } else {
        func_80049894(8, 30, -8, -48);
        func_80049024(8, 164, -8, -6);
    }
    func_80042270();
    if (menu_state.transition < 201 || menu_state.screen != menu_state.next_screen) return;
    if (pak_question != 0 || pak_message != 0) draw_question();
    else if (pak_port < 0 || pak_state != 0) draw_no_pak();
    else draw_notes();
}
