#include "menu_input.h"
#include "native_options.h"
#include "display_list.h"
/* Camera tables in race_world.h; fields of MenuState here. */
#undef target_x
#undef target_y

/* Recovered USA menu panel artwork, runtime 0x80047AD8..0x8004B470 (ROM
 * 0x486D8..0x4C070). Draws the panel that slides between screens, its title,
 * the areas inside it, and the plates of the item list. The game thread calls
 * these while it builds a menu frame.
 * Evidence and contracts: docs/menu-code-source.md. */

#define PANEL_STEP 8                        /* pixels per frame */
#define SETTLED_OPACITY 200                 /* of 255; buttons react from here */

void draw_plate_text(s32 text, s32 x, s32 y, s32 centered);               /* plate font */

/* Display lists of the ROM. Each sets a render mode and loads its picture, or
 * the four palettes of the sunken area. */
#define SUNKEN_PICTURE 0x801f5978u
#define SUNKEN_PALETTE 0x801f5a00u
#define LIST_PANEL_FILL 0x801f8b40u
#define LIST_PLATE_FONT 0x801f8aa0u
#define LIST_AREA_PLAIN 0x801f8be0u
#define LIST_AREA_SUNKEN 0x801f8c40u
#define LIST_BUTTON_RING 0x801f8d28u
#define LIST_BUTTON 0x801f8db0u
#define LIST_BUTTON_PRESSED 0x801f8e38u
#define LIST_VALUE_PLATE 0x801f8ec0u
#define LIST_ARROW_PLATE 0x801f8f48u
#define LIST_ARROW_PLATE_PRESSED 0x801f8fd0u
#define LIST_ARROW_RING 0x801f9058u
#define draw_list(list) draw_command(RUN_LIST, list)

#define RENDER_OPAQUE 0x0f0a7008u
#define COMBINE_PICTURE 0xfffcf238u

/* Rectangles in pixels. The far corner is outside. */
#define RECTANGLE TEXTURED_RECTANGLE
#define RECTANGLE_TURNED TEXTURED_RECTANGLE_TURNED        /* picture columns run down the screen */
#define STEP_FORWARD 0x0400u                /* one texel per pixel */
#define STEP_BACK 0xfc00u
#define STEPS(across, down) (STEP_##across << 16 | STEP_##down)

static u32 corner(s32 x, s32 y) {
    return ((u32)(x * 4) & 0xfff) << 12 | ((u32)(y * 4) & 0xfff);
}

/* Draws the loaded picture from the texel (column, line). */
static void draw_picture(u32 command, s32 left, s32 top, s32 right, s32 bottom, s32 column, s32 line, u32 steps) {
    draw_command(command | corner(right, bottom), corner(left, top));
    draw_command(RECTANGLE_TEXEL, (u32)(column * 32) << 16 | ((u32)(line * 32) & 0xffff));
    draw_command(RECTANGLE_STEP, steps);
}

/* Loads a picture of 16 colours. */
static void load_picture(u32 address, u32 palette, u32 layout, u32 load_size, u32 size) {
    draw_command(SET_PICTURE | PIXELS_PALETTE_16, address);
    draw_command(SET_TILE | PIXELS_PALETTE_16, 0x07000000u | layout);
    load_sync();
    draw_command(LOAD_BLOCK, load_size);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_PALETTE_4 | TILE_LINE(1), palette << 20 | layout);
    draw_command(SET_TILE_SIZE, size);
}

/* A border from one picture of an edge: it is turned and mirrored so that the
 * same side always faces out. The last strip ends right_gap above the corner. */
static void draw_border(s32 left, s32 top, s32 right, s32 bottom, s32 width, s32 right_gap) {
    draw_picture(RECTANGLE, left, top, right - width, top + width, 0, 0, STEPS(FORWARD, FORWARD));
    draw_picture(RECTANGLE_TURNED, left, top + width, left + width, bottom,
                 bottom - top - (width + 1), 0, STEPS(BACK, FORWARD));
    draw_picture(RECTANGLE, left + width, bottom - width, right, bottom,
                 right - left - (width + 1), width - 1, STEPS(BACK, BACK));
    draw_picture(RECTANGLE_TURNED, right - width, top, right, bottom - right_gap,
                 0, width - 1, STEPS(FORWARD, BACK));
}

/* Moves the four edges towards their new places. The items wait meanwhile. */
static void slide_panel(void) {
    const volatile s16 *const target = &menu_state.left;
    volatile s16 *const shown = &menu_state.shown_left;
    for (s32 edge = 0; edge < 4; ++edge) {
        if (shown[edge] == target[edge]) continue;
        menu_state.transition = 0;
        scratch = (s16)(target[edge] - shown[edge]);
        if (scratch > PANEL_STEP) scratch = PANEL_STEP;
        else if (scratch < -PANEL_STEP) scratch = -PANEL_STEP;
        shown[edge] = (s16)(shown[edge] + scratch);
    }
}

/* The panel frame and title. Returns 1 when the panel stands still. */
__attribute__((noinline, section(".recomp_patch")))
s32 draw_menu_panel(void) {
    slide_panel();
    const s32 left = menu_state.shown_left, top = menu_state.shown_top;
    const s32 right = menu_state.shown_right, bottom = menu_state.shown_bottom;
    draw_list(LIST_PANEL_FILL);
    draw_command(FILL_RECTANGLE | ((u32)(right - 1) & 0x3ff) << 14 | ((u32)(bottom - 1) & 0x3ff) << 2,
                 ((u32)left & 0x3ff) << 14 | ((u32)top & 0x3ff) << 2);
    pipe_sync();
    set_render_mode(RENDER_OPAQUE);
    set_combine(COMBINE_PICTURE);
    draw_border(left, top, right, bottom, 4, 2);

    if (left == menu_state.left && right == menu_state.right) {
        const s32 center = left + (((right & ~1) - (left & ~1)) >> 1);
        draw_large_text((s32)menu_words[native_options_title_word(menu_state.screen)],
                        center - 2, top + 6, 1.0f, 255);
    }
    if (menu_state.screen != menu_state.next_screen) return 0;
    if (menu_state.shown_left != menu_state.left || menu_state.shown_top != menu_state.top) return 0;
    if (menu_state.shown_right != menu_state.right || menu_state.shown_bottom != menu_state.bottom) return 0;
    if (menu_state.highlight_delta == 0) menu_state.highlight_delta = 8;
    return 1;
}

/* An area inside the panel, given by the distance of each edge from the same
 * edge of the panel. While the panel is small an area can have no room. */
typedef struct {
    s32 left, top, right, bottom;
} Area;

static Area panel_area(s32 left, s32 top, s32 right, s32 bottom) {
    return (Area){
        (s16)(left + menu_state.shown_left), (s16)(top + menu_state.shown_top),
        (s16)(right + menu_state.shown_right), (s16)(bottom + menu_state.shown_bottom),
    };
}
static s32 has_room(const Area *area) {
    return area->right - area->left >= 16 && area->bottom - area->top >= 16;
}

/* A filled area with an 8-pixel border. */
__attribute__((noinline, section(".recomp_patch")))
void draw_plain_area(s32 left, s32 top, s32 right, s32 bottom) {
    const Area area = panel_area(left, top, right, bottom);
    if (!has_room(&area)) return;
    draw_list(LIST_AREA_PLAIN);
    draw_picture(RECTANGLE, area.left + 2, area.top + 2, area.right - 3, area.bottom - 3, 0, 0,
                 STEPS(FORWARD, FORWARD));
    pipe_sync();
    set_render_mode(RENDER_OPAQUE);
    set_combine(COMBINE_PICTURE);
    set_palette_mode(0x8000u);
    load_palette(0, SUNKEN_PALETTE);
    load_picture(SUNKEN_PICTURE, 0, 0x00090240u, 0x0703f800u, 0x0003c03cu);
    draw_border(area.left, area.top, area.right, area.bottom, 8, 7);
}

/* The border of a sunken area, or of a window for a model. Each side has its
 * own picture, 8 wide and 16 long, which repeats along the side. */
#define SIDE_PICTURES 0x801f7740u
#define SIDE_PICTURE_SIZE 0x70u         /* 8 by 16 texels of 4 bits fill the first 0x40 */
#define load_side(side, layout) \
    load_picture(SIDE_PICTURES + (side) * SIDE_PICTURE_SIZE, side, layout, 0x0701f800u, 0x0003c01cu)

__attribute__((noinline, section(".recomp_patch")))
void draw_sunken_area(s32 left, s32 top, s32 right, s32 bottom) {
    const Area area = panel_area(left, top, right, bottom);
    if (!has_room(&area)) return;
    const u32 steps = STEPS(FORWARD, FORWARD);
    draw_list(LIST_AREA_SUNKEN);
    load_side(0, 0x0008c240u);
    draw_picture(RECTANGLE, area.left, area.top, area.right - 8, area.top + 8, 8, 0, steps);
    load_side(1, 0x0008c230u);
    draw_picture(RECTANGLE, area.right - 8, area.top, area.right, area.bottom - 8, 0, 0, steps);
    load_side(2, 0x0008c230u);
    draw_picture(RECTANGLE, area.left + 8, area.bottom - 8, area.right, area.bottom,
                 area.left - area.right + 16, 0, steps);
    load_side(3, 0x0008c230u);
    draw_picture(RECTANGLE, area.left, area.top + 8, area.left + 8, area.bottom,
                 0, area.top - area.bottom + 16, steps);
}

/* Opacity of what follows; the colour stays dark grey. */
static void set_opacity(s32 opacity) { draw_command(SET_PRIMITIVE_COLOR, 0x18181800u | ((u32)opacity & 0xff)); }

/* An item that cannot be chosen is drawn at half the opacity. Doubling it
 * again drops the lowest bit, as the original does. */
static void begin_dimmed(void) {
    menu_state.transition = (s16)(menu_state.transition >> 1);
    set_opacity(menu_state.transition);
}
static void end_dimmed(void) {
    pipe_sync();
    menu_state.transition = (s16)(menu_state.transition << 1);
    set_opacity(menu_state.transition);
}

static s32 is_pressed(s32 index) {
    return index == menu_state.next_item && (menu_pads[menu_state.port].buttons & BUTTONS_CONFIRM)
        && menu_state.transition >= SETTLED_OPACITY;
}

/* A plate or ring whose picture is wider than needed: the left part comes from
 * the start of the picture and the right part from its end. */
static void draw_plate(s32 x, s32 y, s32 to_left, s32 to_right, s32 above, s32 below, s32 picture_width) {
    draw_picture(RECTANGLE, x - to_left, y - above, x, y + below, 0, 0, STEPS(FORWARD, FORWARD));
    draw_picture(RECTANGLE, x, y - above, x + to_right, y + below, picture_width - to_right, 0,
                 STEPS(FORWARD, FORWARD));
}

/* The blinking ring around the selected item. */
static void begin_ring(u32 list) {
    draw_list(list);
    set_opacity(menu_state.highlight);
}
static void end_ring(void) {
    pipe_sync();
    set_opacity(menu_state.transition);
}
static void draw_button_ring(s32 x, s32 y, s32 to_left, s32 to_right) {
    begin_ring(LIST_BUTTON_RING);
    draw_plate(x, y, to_left, to_right, 13, 13, 64);
    end_ring();
}

/* A button with its word. Pressing moves the word one pixel down and right. */
__attribute__((noinline, section(".recomp_patch")))
void draw_menu_button(s32 label, s32 width, s32 x, s32 y, s32 availability) {
    const s32 center = (s16)x, middle = (s16)y, index = (s16)availability;
    const s32 half = (s16)width >> 1;
    const s32 pressed = is_pressed(index);
    draw_list(pressed ? LIST_BUTTON_PRESSED : LIST_BUTTON);
    if (index < 0) begin_dimmed();
    draw_plate(center, middle, half, half, 10, 11, 64);
    draw_list(LIST_PLATE_FONT);
    draw_plate_text((s32)menu_words[(s16)label], center + pressed, middle - 4 + pressed, 1);
    if (index == menu_state.next_item) draw_button_ring(center, middle, half, (s16)(half - 1));
    else if (index < 0) end_dimmed();
}

/* The cursor of the name entry screen. */
__attribute__((noinline, section(".recomp_patch")))
void draw_name_cursor(void) {
    draw_button_ring(menu_state.cursor_x, menu_state.cursor_y, 13, 12);
}

/* A plate that shows one of three words, or the text buffer for value -1. */
__attribute__((noinline, section(".recomp_patch")))
void draw_menu_value(s32 choice_0, s32 choice_1, s32 choice_2, s32 x, s32 y, s32 value) {
    const s32 center = (s16)x, middle = (s16)y;
    s32 text;
    draw_list(LIST_VALUE_PLATE);
    draw_plate(center, middle, 48, 48, 10, 11, 96);
    draw_list(LIST_PLATE_FONT);
    switch ((s16)value) {
    case -1: text = (s32)text_buffer; break;
    case 0: text = (s32)menu_words[(s16)choice_0]; break;
    case 1: text = (s32)menu_words[(s16)choice_1]; break;
    case 2: text = (s32)menu_words[(s16)choice_2]; break;
    default: return;
    }
    draw_plate_text(text, center, middle - 4, 1);
}

/* An arrow button. Directions are up, down, left and right. */
#define ARROW_PICTURES 0x801f7900u          /* 16 by 7, each followed by its palette */
#define ARROW_STRIDE 0x68u
#define ARROW_PALETTE 0x40u

__attribute__((noinline, section(".recomp_patch")))
void draw_menu_arrow(s32 direction, s32 x, s32 y, s32 availability) {
    const s32 arrow = (s16)direction, center = (s16)x, middle = (s16)y, index = (s16)availability;
    const s32 pressed = is_pressed(index);
    draw_list(pressed ? LIST_ARROW_PLATE_PRESSED : LIST_ARROW_PLATE);
    if (index < 0) begin_dimmed();
    draw_picture(RECTANGLE, center - 16, middle - 6, center + 16, middle + 7, 0, 0, STEPS(FORWARD, FORWARD));
    if (arrow >= 0 && arrow < 4) {
        const u32 picture = ARROW_PICTURES + (u32)arrow * ARROW_STRIDE;
        load_palette(0, picture + ARROW_PALETTE);
        load_picture(picture, 0, 0x0008c240u, 0x0701b800u, 0x0003c018u);
    }
    draw_picture(RECTANGLE, center - 8 + pressed, middle - 3 + pressed, center + 8 + pressed, middle + 4 + pressed,
                 0, 0, STEPS(FORWARD, FORWARD));
    if (index == menu_state.next_item) {
        begin_ring(LIST_ARROW_RING);
        draw_picture(RECTANGLE, center - 32, middle - 10, center + 32, middle + 11, 0, 0, STEPS(FORWARD, FORWARD));
        end_ring();
    } else if (index < 0) {
        end_dimmed();
    }
}
