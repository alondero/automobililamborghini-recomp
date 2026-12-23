#include "display_list.h"

/* Recovered USA title screens and screen changes, runtime 0x80037510..
 * 0x80037DA4, 0x80037FD8..0x8003816C and 0x800448DC..0x80044FDC. The game state
 * machine calls the setup and update functions on the game thread, one update
 * for each frame. The first screen shows the logo with the Controller Pak
 * notices, the second one the license text. The menu screens share the frame
 * setup, the screen change and the picture drawing.
 * Evidence: docs/menu-code-source.md. */

#define ENTRY __attribute__((noinline, section(".recomp_patch")))

#define task_index S16_AT(0x8008c184u)
#define task_slot (0x800bf1d8u + (u32)((s32)task_index * 0x7a50))
#define task_picture U32_AT(task_slot + 0x7a48u)
#define task_matrices U32_AT(0x800a2bfcu)
#define asset_segment U32_AT(0x800a39c8u)
#define physical(address) ((u32)(address) + 0x80000000u)

#define television_type U32_AT(0x80000300u)
enum { NTSC = 1, MPAL = 2 };
#define VIDEO_MODE_NTSC 0x8008c540u
#define VIDEO_MODE_MPAL 0x8008ce00u

#define game_state S16_AT(0x800ce6acu)
enum { STATE_TITLE = 3, STATE_MENU = 5, STATE_MENU_RUNNING = 6 };

/* The fade of the whole screen, stepped by the state machine. */
#define fade_step S16_AT(0x800a2d04u)
#define fade_delay S16_AT(0x800a2d06u)
#define fade_level S16_AT(0x800a2d08u)          /* 0 is black, 255 is clear */

#define screen_updates S16_AT(0x800985acu)      /* updates a title screen still stays */
#define FADE_OUT_AT 50
#define menu_port S16_AT(0x800a39dau)
#define save_needed S16_AT(0x800a3a58u)
#define D_800985AE S16_AT(0x800985aeu)

/* The open menu screen, the next one, and the way back. */
#define menu_screen S16_AT(0x80098560u)
#define menu_next S16_AT(0x80098562u)
#define menu_depth S16_AT(0x80098564u)
#define menu_history S16S(0x80098568u)
#define menu_can_return S16S(0x80089a94u)       /* by screen; 0 is never returned to */
#define transition S16_AT(0x80098592u)
#define transition_out_step S16_AT(0x80098596u)
#define transition_step S16_AT(0x80098598u)
enum { SCREEN_RACE_RESULTS = 25, SCREEN_STATISTICS = 27, SCREEN_SPLIT_RESULTS = 28 };

/* Controller Pak notices for the first screen, as text numbers, or -1. */
#define PAK_NOTICES 4
#define pak_notice S16S(0x800986b0u)
#define menu_text ((const u32 *)0x801e9eb0u)
#define MENU_DATA_ROM 0x149610u
#define MENU_DATA 0x801e9eb0u
#define MENU_DATA_SIZE 0xfb70u

#define LOGO_PICTURE 0x801ebbc0u
#define LIST_SMALL_FONT 0x80166ff0u
#define OPAQUE 256

void func_80008E08(u32 rom, u32 target, u32 size);
void func_800389A4(void);                       /* loads the menu's data and scene */
void func_8003CD84(void);                       /* prepares the next menu screen */
void func_8004D468(u32 text, s32 x, s32 y, s32 centered);       /* small font */
void func_80050274(void);                       /* leaves the results or saves */
void func_80073DD0(s32 black);
void func_80075C60(u32 video_mode);
void func_800454DC(u32 picture, s32 x, s32 y, s32 piece_width, s32 piece_height, s32 width,
                   s32 height, s32 alpha);

static void draw_list(u32 list) { draw_command(0x06000000u, list); }

/* Starts the display list of a flat screen: segments, clearing, and the modes
 * of the 2D drawing. */
ENTRY void func_80038110(void) {
    task_matrices = task_slot + 0x68;
    display_list_cursor = task_matrices + 0x1c0;
    matrix_index = (s16)(task_index << 9);
    draw_command(0xbc000006u, 0);
    draw_command(0xbc000406u, physical(asset_segment));
    draw_command(0xbc000806u, physical(task_picture));
    draw_list(0x8011efd8u);
    draw_list(0x8011ef98u);
    draw_command(0xf7000000u, 0x00071fffu);
    draw_list(0x8011f100u);
    draw_list(0x8011f2a0u);
    clear_geometry(0x00033205u);
}

/* Opens a menu screen. A negative number leaves the menus: the screen fades
 * out instead, and no screen is remembered. */
ENTRY void func_800383A8(s32 screen_argument) {
    const s16 screen = (s16)screen_argument;
    if (menu_screen == screen) return;
    if (screen >= 0) {
        if (menu_can_return[menu_screen] != 0 && menu_history[menu_depth] != menu_screen) {
            menu_history[menu_depth] = menu_screen;
            ++menu_depth;
        }
    } else {
        fade_level = 255;
        fade_step = -24;
        fade_delay = 0;
    }
    menu_next = screen;
    transition_out_step = -32;
    transition_step = 0;
    transition = 0;
}

/* Sets the picture format of the menus. */
ENTRY void func_80038498(void) {
    switch (television_type) {
    case NTSC:
        func_80075C60(VIDEO_MODE_NTSC);
        break;
    case MPAL:
        func_80075C60(VIDEO_MODE_MPAL);
        break;
    default:
        func_80073DD0(0);
    }
}

static void load_menu_data(void) {
    func_80038498();
    func_80008E08(MENU_DATA_ROM, MENU_DATA, MENU_DATA_SIZE);
}

static void draw_logo(void) {
    func_800454DC(LOGO_PICTURE, 36, 28, 64, 16, 256, 48, OPAQUE);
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
ENTRY void func_80038520(void) {
    load_menu_data();
    fade_level = 0;
    fade_step = 32;
    fade_delay = 15;
    screen_updates = 180;
}

ENTRY void func_80038598(void) {
    func_80038110();
    draw_logo();
    for (s32 i = 0; i < PAK_NOTICES; ++i)
        if (pak_notice[i] >= 0) func_8004D468(menu_text[pak_notice[i]], 160, 110 + 12 * i, 1);
    count_down(-32, STATE_TITLE);
}

/* Second screen: the logo and the license. */
ENTRY void func_80038794(void) {
    load_menu_data();
    race_phase = -1;
    fade_level = 0;
    fade_step = 5;
    fade_delay = 30;
    screen_updates = 200;
}

ENTRY void func_80038818(void) {
    func_80038110();
    draw_logo();
    func_8004D468(0x8008dff0u, 160, 100, 1);    /* THE TRADEMARKS */
    func_8004D468(0x8008e000u, 160, 111, 1);    /* AUTOMOBILI LAMBORGHINI */
    func_8004D468(0x8008e018u, 160, 122, 1);    /* AND DIABLO ARE OWNED BY, */
    func_8004D468(0x8008e034u, 160, 133, 1);    /* AND USED UNDER LICENSE FROM, */
    func_8004D468(0x8008e054u, 160, 144, 1);    /* AUTOMOBILI LAMBORGHINI S.P.A., ITALY */
    func_8004D468(0x8008e07cu, 160, 190, 1);    /* LICENSED BY NINTENDO */
    count_down(-5, STATE_MENU);
}

/* The main menu. With new records it asks to save them first. */
ENTRY void func_80038BD8(void) {
    func_800389A4();
    if (save_needed == 0) return;
    menu_port = 0;
    func_80050274();
    if (menu_next >= 0) {
        func_8003CD84();
        transition_out_step = 32;
    } else if (game_state == STATE_MENU) {
        game_state = STATE_MENU_RUNNING;
        fade_level = 0;
        fade_step = 16;
        fade_delay = 15;
    }
}

static void open_results(s16 screen) {
    func_800389A4();
    menu_next = screen;
    func_8003CD84();
    D_800985AE = 0;
    menu_port = 0;
}

ENTRY void func_80038C88(void) { open_results(SCREEN_RACE_RESULTS); }
ENTRY void func_80038CD4(void) { open_results(SCREEN_STATISTICS); }
ENTRY void func_80038D20(void) { open_results(SCREEN_SPLIT_RESULTS); }

/* Twelve-bit fields hold a position in quarter pixels. */
#define QUARTERS(pixels) ((u32)((pixels) << 2) & 0xfffu)
#define CORNER(x, y) (QUARTERS(x) << 12 | QUARTERS(y))

/* One piece of the picture, through the texture memory. */
static void draw_piece(u32 picture, s32 picture_width, s32 left, s32 width, s32 height, s32 x, s32 y) {
    const u32 line = ((u32)((width * 2 + 7) >> 3) & 0x1ffu) << 9;
    const u32 last = CORNER(left + width - 1, height - 1);
    draw_command(0xfd100000u | ((u32)(picture_width - 1) & 0xfffu), picture);
    draw_command(0xf5100000u | line, 0x07014060u);
    load_sync();
    draw_command(0xf4000000u | QUARTERS(left) << 12, 0x07000000u | last);
    pipe_sync();
    draw_command(0xf5100000u | line, 0x00014060u);
    draw_command(0xf2000000u | QUARTERS(left) << 12, last);
    draw_command(0xe4000000u | CORNER(x + left + width, y + height), CORNER(x + left, y));
    draw_command(0xb4000000u, 0);
    draw_command(0xb3000000u, 0x04000400u);
}

/* Draws a picture of 16-bit pixels in pieces that fit the texture memory.
 * Below 256, alpha blends it over the screen. */
ENTRY void func_800454DC(u32 picture, s32 x, s32 y, s32 piece_width, s32 piece_height_argument,
                         s32 width_argument, s32 height_argument, s32 alpha) {
    const s16 width = (s16)width_argument, height = (s16)height_argument;
    s16 piece_height = (s16)piece_height_argument;
    pipe_sync();
    draw_command(0xba001402u, 0);
    draw_command(0xba000c02u, 0);
    set_palette_mode(0);
    draw_command(0xba001301u, 0);
    clear_geometry(0x00033205u);
    if ((s16)alpha < OPAQUE) {
        set_render_mode(0x005041c8u);
        draw_command(0xfcff97ffu, 0xff2cfe7fu);
        draw_command(0xfa000000u, (u8)alpha);
    } else {
        set_render_mode(0x00553048u);
        set_combine(0xfffcf279u);
    }
    draw_command(0xbb000001u, 0xffffffffu);
    for (s16 top = 0; top < height; top = (s16)(top + piece_height)) {
        /* The last row of pieces. The original keeps what does not fit
         * rather than what is left, so only whole rows come out right. */
        if (height < top + piece_height) piece_height = (s16)(top + piece_height - height);
        for (s16 left = 0; left < width; left = (s16)(left + (s16)piece_width))
            draw_piece(picture, width, left, (s16)piece_width, piece_height, (s16)x, top + (s16)y);
        picture += (u32)(piece_height * width * 2);
    }
    pipe_sync();
    draw_command(0xba000c02u, 0x2000);
    set_two_cycles();
}
