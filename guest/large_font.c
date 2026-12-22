#include "display_list.h"

/* Recovered USA large font, func_8004C070, runtime 0x8004B470..0x8004C0B4
 * (ROM 0x4C070..0x4CCB4). Draws a centred string at any scale, for the race
 * places, the banners and the countdown. It walks the character set and draws
 * every use of a character together, so each picture is loaded once.
 * Evidence and contracts: docs/race-helpers-source.md. */

#define glyph_left S16S(0x8016f650u)            /* by place in the string */
#define letter_width ((const s16 *)0x8015da20u) /* 'A' to '[' */
#define glyph_pictures 0x8014a820u              /* 24 by 24, 32 bits: 'A' to ']', then '1' */
#define PICTURE_BYTES 0x900
#define LETTERS 27
#define DIGITS 10

#define next_char row
#define glyph_loaded D_8009870A
#define glyph_shade U16_AT(0x80098696u)
#define picture_offset scratch_word

#define DIGIT_WIDTH 16.0f
#define OTHER_WIDTH 14.0f
#define WIDE_W 4
#define GLYPH_SIZE 24.0f
#define HALF_GLYPH 12.0f

/* The game has no large 0, 7, 8 or 9. The host makes them from the small font
 * and returns their address; for the other digits it returns the one given. */
u32 lambo_get_digit_texture(s32 digit, u32 address);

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
    draw_command(0xfd180000u, picture);
    draw_command(0xf5180000u, 0x07094250u);
    load_sync();
    draw_command(0xf3000000u, 0x0723f0abu);
    pipe_sync();
    draw_command(0xf5180c00u, 0x00094250u);
    draw_command(0xf2000000u, 0x0005c05cu);
}

static u32 corner(s32 x, s32 y) {
    return ((u32)(x * 4) & 0xfff) << 12 | ((u32)(y * 4) & 0xfff);
}

static void draw_glyph(const Line *line, s32 left) {
    const u32 shade = glyph_shade & 0xff, step = (u16)line->step;
    draw_command(0xfa000000u, shade << 24 | shade << 16 | shade << 8 | (u32)(line->opacity & 0xff));
    draw_command(0xe4000000u | corner(left + line->size, line->top + line->size), corner(left, line->top));
    draw_command(0xb4000000u, 0);
    draw_command(0xb3000000u, step << 16 | step);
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
void func_8004C070(u32 string, s32 x, s32 y, f32 scale, s32 opacity) {
    Line line = {.text = (const u8 *)string, .opacity = (s16)opacity};
    if (line.text[0] == 0) return;
    pipe_sync();
    draw_command(0xba000c02u, 0x2000u);         /* smooth texture filter */
    set_palette_mode(0);
    draw_command(0xba001301u, 0);               /* no perspective */
    set_render_mode(0x0c1841c8u);
    draw_command(0xfc1197ffu, 0xfffffe38u);
    draw_command(0xbb000001u, 0xffffffffu);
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
