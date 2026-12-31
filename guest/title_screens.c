#include "display_list.h"
#include "menu_input.h"
#include "native_options.h"
#include "rom_ranges.h"
#include "task_slot.h"
#include "pak_state.h"

/* Recovered USA title screens and screen changes, runtime 0x80037510..
 * 0x80037DA4, 0x80037FD8..0x8003816C and 0x800448DC..0x80044FDC. The game state
 * machine calls the setup and update functions on the game thread, one update
 * for each frame. The first screen shows the logo with the Controller Pak
 * notices, the second one the license text. The menu screens share the frame
 * setup, the screen change and the picture drawing.
 * Evidence: docs/menu-code-source.md. */

#define ENTRY __attribute__((noinline, section(".recomp_patch")))



/* The fade of the whole screen, stepped by the state machine. */

#define screen_updates S16_AT(0x800985acu)      /* updates a title screen still stays */
#define FADE_OUT_AT 50

/* The open menu screen, the next one, and the way back. */
#define menu_can_return S16S(0x80089a94u)       /* by screen; 0 is never returned to */
enum { SCREEN_RACE_RESULTS = 25, SCREEN_STATISTICS = 27, SCREEN_SPLIT_RESULTS = 28 };

/* Controller Pak notices for the first screen, as text numbers, or -1. */
#define PAK_NOTICES 4

/* The license text, in the program itself. */
#define TEXT_THE_TRADEMARKS 0x8008dff0u
#define TEXT_AUTOMOBILI_LAMBORGHINI 0x8008e000u
#define TEXT_AND_DIABLO 0x8008e018u         /* AND DIABLO ARE OWNED BY, */
#define TEXT_AND_USED 0x8008e034u           /* AND USED UNDER LICENSE FROM, */
#define TEXT_OWNER 0x8008e054u              /* AUTOMOBILI LAMBORGHINI S.P.A., ITALY */
#define TEXT_NINTENDO 0x8008e07cu           /* LICENSED BY NINTENDO */

#define LOGO_PICTURE 0x801ebbc0u
#define OPAQUE 256

void load_from_rom(u32 rom, u32 target, u32 size);
void set_up_menu_scene(void);                       /* loads the menu's data and scene */
void set_up_menu_screen(void);                       /* prepares the next menu screen */
void save_records_and_leave(void);                       /* leaves the results or saves */
void blank_picture(s32 black);
void set_video_mode(u32 video_mode);
void draw_picture_in_pieces(u32 picture, s32 x, s32 y, s32 piece_width, s32 piece_height, s32 width,
                   s32 height, s32 alpha);

static void draw_list(u32 list) { draw_command(RUN_LIST, list); }

/* Starts the display list of a flat screen: segments, clearing, and the modes
 * of the 2D drawing. */
ENTRY void begin_flat_screen(void) {
    task_matrices = (u32)this_slot->matrices;
    display_list_cursor = task_matrices + sizeof this_slot->matrices;
    matrix_index = (s16)(task_index << 9);
    draw_command(SET_SEGMENT(SEGMENT_NONE), 0);
    draw_command(SET_SEGMENT(SEGMENT_ASSETS), rsp_address(asset_segment));
    draw_command(SET_SEGMENT(SEGMENT_PICTURE), rsp_address(this_slot->picture));
    draw_list(LIST_VIEW_FULL);
    draw_list(LIST_PLAIN_MODES);
    draw_command(SET_FILL_COLOR, 0x00071fffu);
    draw_list(LIST_FILL_SCREEN);
    draw_list(LIST_SCENE_MODES);
    clear_geometry(0x00033205u);
}

/* Opens a menu screen. A negative number leaves the menus: the screen fades
 * out instead, and no screen is remembered. */
ENTRY void change_screen(s32 screen_argument) {
    const s16 screen = (s16)screen_argument;
    if (menu_screen == screen) return;
    if (screen >= 0) {
        /* The ROM Back table ends at screen 31; port screens stay returnable. */
        if ((native_options_screen(menu_screen) || menu_can_return[menu_screen] != 0) &&
            menu_history[menu_depth] != menu_screen) {
            menu_history[menu_depth] = menu_screen;
            ++menu_depth;
        }
    } else {
        fade_level = 255;
        fade_step = -24;
        fade_delay = 0;
    }
    menu_next = screen;
    menu_screen_step = -32;
    menu_highlight_step = 0;
    menu_highlight = 0;
}

/* Sets the picture format of the menus. */
ENTRY void set_menu_picture_format(void) {
    switch (television_type) {
    case NTSC:
        set_video_mode(VIDEO_MODE_NTSC);
        break;
    case MPAL:
        set_video_mode(VIDEO_MODE_MPAL);
        break;
    default:
        blank_picture(0);
    }
}

static void load_menu_data(void) {
    set_menu_picture_format();
    load_from_rom(MENU_DATA_ROM, MENU_OR_RACE_DATA, RACE_DATA_ROM - MENU_DATA_ROM);
}

static void draw_logo(void) {
    draw_picture_in_pieces(LOGO_PICTURE, 36, 28, 64, 16, 256, 48, OPAQUE);
    draw_list(LIST_SMALL_FONT);
}

/* Counts a title screen down. It fades out near the end, and the next state
 * starts when the screen is black. */
static void count_down(s16 fade_out_step, s16 next_state) {
    if (screen_updates == 0) {
        if (fade_level == 0) game_state = next_state;
        return;
    }
    --screen_updates;
    if (screen_updates == FADE_OUT_AT) fade_step = fade_out_step;
}

/* First screen: the logo and up to four Controller Pak notices. */
ENTRY void set_up_logo_screen(void) {
    load_menu_data();
    fade_level = 0;
    fade_step = 32;
    fade_delay = 15;
    screen_updates = 180;
}

ENTRY void draw_logo_screen(void) {
    begin_flat_screen();
    draw_logo();
    for (s32 i = 0; i < PAK_NOTICES; ++i)
        if (pak_notice[i] >= 0) draw_small_text(menu_text[pak_notice[i]], 160, 110 + 12 * i, 1);
    count_down(-32, STATE_TITLE);
}

/* Second screen: the logo and the license. */
ENTRY void set_up_license_screen(void) {
    load_menu_data();
    race_phase = PHASE_MENUS;
    fade_level = 0;
    fade_step = 5;
    fade_delay = 30;
    screen_updates = 200;
}

ENTRY void draw_license_screen(void) {
    begin_flat_screen();
    draw_logo();
    draw_small_text(TEXT_THE_TRADEMARKS, 160, 100, 1);
    draw_small_text(TEXT_AUTOMOBILI_LAMBORGHINI, 160, 111, 1);
    draw_small_text(TEXT_AND_DIABLO, 160, 122, 1);
    draw_small_text(TEXT_AND_USED, 160, 133, 1);
    draw_small_text(TEXT_OWNER, 160, 144, 1);
    draw_small_text(TEXT_NINTENDO, 160, 190, 1);
    count_down(-5, STATE_MENU);
}

/* The main menu. With new records it asks to save them first. */
ENTRY void set_up_main_menu(void) {
    set_up_menu_scene();
    if (save_needed == 0) return;
    menu_port = 0;
    save_records_and_leave();
    if (menu_next >= 0) {
        set_up_menu_screen();
        menu_screen_step = 32;
    } else if (game_state == STATE_MENU) {
        game_state = STATE_MENU + RUNNING;
        fade_level = 0;
        fade_step = 16;
        fade_delay = 15;
    }
}

static void open_results(s16 screen) {
    set_up_menu_scene();
    menu_next = screen;
    set_up_menu_screen();
    menu_state.port = 0;
    menu_port = 0;
}

ENTRY void set_up_race_results(void) { open_results(SCREEN_RACE_RESULTS); }
ENTRY void set_up_championship_statistics(void) { open_results(SCREEN_STATISTICS); }
ENTRY void set_up_split_results(void) { open_results(SCREEN_SPLIT_RESULTS); }

/* Twelve-bit fields hold a position in quarter pixels. */
#define QUARTERS(pixels) ((u32)((pixels) << 2) & 0xfffu)
#define CORNER(x, y) (QUARTERS(x) << 12 | QUARTERS(y))

/* One piece of the picture, through the texture memory. */
static void draw_piece(u32 picture, s32 picture_width, s32 left, s32 width, s32 height, s32 x, s32 y) {
    const u32 line = ((u32)((width * 2 + 7) >> 3) & 0x1ffu) << 9;
    const u32 last = CORNER(left + width - 1, height - 1);
    draw_command(SET_PICTURE | PIXELS_COLOR_16 | ((u32)(picture_width - 1) & 0xfffu), picture);
    draw_command(SET_TILE | PIXELS_COLOR_16 | line, 0x07014060u);
    load_sync();
    draw_command(LOAD_TILE | QUARTERS(left) << 12, 0x07000000u | last);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_COLOR_16 | line, 0x00014060u);
    draw_command(SET_TILE_SIZE | QUARTERS(left) << 12, last);
    draw_command(TEXTURED_RECTANGLE | CORNER(x + left + width, y + height), CORNER(x + left, y));
    draw_command(RECTANGLE_TEXEL, 0);
    draw_command(RECTANGLE_STEP, ONE_TEXEL_PER_PIXEL);
}

/* Draws a picture of 16-bit pixels in pieces that fit the texture memory.
 * Below 256, alpha blends it over the screen. */
ENTRY void draw_picture_in_pieces(u32 picture, s32 x, s32 y, s32 piece_width, s32 piece_height_argument,
                         s32 width_argument, s32 height_argument, s32 alpha) {
    const s16 width = (s16)width_argument, height = (s16)height_argument;
    s16 piece_height = (s16)piece_height_argument;
    pipe_sync();
    draw_command(SET_CYCLES, ONE_CYCLE);
    draw_command(SET_TEXTURE_FILTER, FILTER_NONE);
    set_palette_mode(0);
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);
    clear_geometry(0x00033205u);
    if ((s16)alpha < OPAQUE) {
        set_render_mode(0x005041c8u);
        draw_command(SET_COMBINE | 0xff97ff, 0xff2cfe7fu);
        draw_command(SET_PRIMITIVE_COLOR, (u8)alpha);
    } else {
        set_render_mode(0x00553048u);
        set_combine(0xfffcf279u);
    }
    draw_command(TEXTURE_ON, 0xffffffffu);
    for (s16 top = 0; top < height; top = (s16)(top + piece_height)) {
        /* The last row of pieces. The original keeps what does not fit
         * rather than what is left, so only whole rows come out right. */
        if (height < top + piece_height) piece_height = (s16)(top + piece_height - height);
        for (s16 left = 0; left < width; left = (s16)(left + (s16)piece_width))
            draw_piece(picture, width, left, (s16)piece_width, piece_height, (s16)x, top + (s16)y);
        picture += (u32)(piece_height * width * 2);
    }
    pipe_sync();
    draw_command(SET_TEXTURE_FILTER, FILTER_SMOOTH);
    set_two_cycles();
}
