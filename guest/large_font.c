#include "display_list.h"

/* Recovered USA large font, draw_large_text, runtime 0x8004B470..0x8004C0B4
 * (ROM 0x4C070..0x4CCB4). Draws a centred string at any scale, for the race
 * places, the banners and the countdown. It walks the character set and draws
 * every use of a character together, so each picture is loaded once.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define letter_width ((const s16 *)0x8015da20u) /* 'A' to '[' */
#define glyph_pictures 0x8014a820u              /* 24 by 24, 32 bits: 'A' to ']', then '1' */
#define PICTURE_BYTES 0x900
#define LETTERS 27
#define DIGITS 10

#define next_char row
#define glyph_loaded fourth_index
#define glyph_shade unsigned_index
#define picture_offset scratch_word

#define DIGIT_WIDTH 16.0f
#define OTHER_WIDTH 14.0f
#define WIDE_W 4
#define GLYPH_SIZE 24.0f
#define HALF_GLYPH 12.0f

/* The game has no large 0, 7, 8 or 9. The host makes them from the small font
 * and returns their address; for the other digits it returns the one given. */

typedef struct {
    const u8 *text;
    s32 length;
    s16 size, step, top;
    s16 opacity;
} Line;

/* Finds the left edge of every character from the start of the line. */
static s16 measure(Line *line, f32 scale) {
    s16 width = 0;
    line->length = 0;
    next_char = line->text[0];
    while (next_char != 0) {
        if (next_char == 'W') width = (s16)(width + WIDE_W);
        glyph_left[line->length] = width;
        ++line->length;
        next_char = (s16)(next_char - '0');
        if (next_char >= 0 && next_char < DIGITS) {
            width = (s16)(width + (s16)(s32)(DIGIT_WIDTH * scale));
        } else {
            next_char = (s16)(next_char - ('A' - '0'));
            if (next_char >= 0 && next_char < LETTERS)
                width = (s16)(width + (s16)(s32)((f32)letter_width[next_char] * scale));
            else
                width = (s16)(width + (s16)(s32)(OTHER_WIDTH * scale));
        }
        next_char = line->text[line->length];
    }
    return width;
}

static void load_glyph(u32 picture) {
    draw_command(SET_PICTURE | PIXELS_COLOR_32, picture);
    draw_command(SET_TILE | PIXELS_COLOR_32, 0x07094250u);
    load_sync();
    draw_command(LOAD_BLOCK, 0x0723f0abu);
    pipe_sync();
    draw_command(SET_TILE | PIXELS_COLOR_32 | TILE_LINE(6), 0x00094250u);
    draw_command(SET_TILE_SIZE, 0x0005c05cu);
}

static u32 corner(s32 x, s32 y) {
    return ((u32)(x * 4) & 0xfff) << 12 | ((u32)(y * 4) & 0xfff);
}

static void draw_glyph(const Line *line, s32 left) {
    const u32 shade = glyph_shade & 0xff, step = (u16)line->step;
    draw_command(SET_PRIMITIVE_COLOR, shade << 24 | shade << 16 | shade << 8 | (u32)(line->opacity & 0xff));
    draw_command(TEXTURED_RECTANGLE | corner(left + line->size, line->top + line->size), corner(left, line->top));
    draw_command(RECTANGLE_TEXEL, 0);
    draw_command(RECTANGLE_STEP, step << 16 | step);
}

/* Draws the characters first to last. The line grows brighter to the right. */
static void draw_set(const Line *line, s32 first, s32 last, s32 first_picture) {
    const s32 shade_step = 0xd80000 / line->length;
    for (s32 glyph = first; glyph <= last; ++glyph) {
        s32 shade = 0x200000;
        glyph_loaded = 0;
        for (counter = 0; line->text[counter] != 0; ++counter) {
            shade += shade_step;
            if (line->text[counter] != glyph) continue;
            if (glyph_loaded == 0) {
                picture_offset = (glyph - first + first_picture) * PICTURE_BYTES;
                u32 picture = glyph_pictures + (u32)picture_offset;
                if (first == '0') picture = lambo_get_digit_texture(glyph - first, picture);
                load_glyph(picture);
                ++glyph_loaded;
            }
            glyph_shade = (u16)(shade >> 16);
            draw_glyph(line, glyph_left[counter]);
        }
    }
}

__attribute__((section(".recomp_patch")))
void draw_large_text(u32 string, s32 x, s32 y, f32 scale, s32 opacity) {
    Line line = {.text = (const u8 *)string, .opacity = (s16)opacity};
    if (line.text[0] == 0) return;
    pipe_sync();
    draw_command(SET_TEXTURE_FILTER, FILTER_SMOOTH);         /* smooth texture filter */
    set_palette_mode(0);
    draw_command(SET_PERSPECTIVE_TEXTURE, PERSPECTIVE_OFF);               /* no perspective */
    set_render_mode(0x0c1841c8u);
    draw_command(SET_COMBINE | 0x1197ff, 0xfffffe38u);
    draw_command(TEXTURE_ON, 0xffffffffu);
    const s16 left = (s16)((s16)x - (measure(&line, scale) >> 1));
    counter = 0;
    do {
        glyph_left[counter] = (s16)(glyph_left[counter] + left);
        ++counter;
    } while (counter != line.length);
    line.size = (s16)(s32)(GLYPH_SIZE * scale);
    line.step = (s16)(s32)(1024.0f / scale);
    line.top = (s16)(s32)((f32)(s16)y + (HALF_GLYPH - HALF_GLYPH * scale));
    draw_set(&line, 'A', '\\', 0);
    draw_set(&line, '0', '9', 27);
}
