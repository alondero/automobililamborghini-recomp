#include "menu_input.h"
#include "display_list.h"

/* Recovered USA menu and HUD text, runtime 0x8004C0B4..0x8004D0B8 (ROM
 * 0x4CCB4..0x4DCB8). Draws a string in one of three
 * fonts at its own size and writes numbers into the text buffer. The large
 * scaled font is in guest/large_font.c.
 * Evidence and contracts: docs/menu-code-source.md. */

/* The string being drawn, by place in it. The fonts share these arrays. There
 * is room for 64 characters. */
#define line_codes ((u16 *)0x8016f5d0u)     /* chrome font: characters still to draw */
#define line_left S16S(0x8016f650u)         /* chrome font: left edges */
#define line_glyphs S16S(0x8016f650u)       /* other fonts: pictures, then LINE_END */
#define LINE_END 255

#define text_buffer ((u8 *)0x801797e0u)
#define powers_of_ten ((const s16 *)0x80089b0cu)    /* 0, 10, 100, 1000, 10000, then wrapped */
#define PLACE_MAX 7

static u32 corner(s32 x, s32 y) {
    return ((u32)(x * 4) & 0xfff) << 12 | ((u32)(y * 4) & 0xfff);
}

/* Draws from one column of the loaded picture, one texel per pixel. */
static void draw_glyph(s32 left, s32 top, s32 width, s32 height, s32 column) {
    draw_command(0xe4000000u | corner(left + width, top + height), corner(left, top));
    draw_command(0xb4000000u, (u32)(column * 32) << 16);
    draw_command(0xb3000000u, 0x04000400u);
}

/* The chrome font. Each character is a 16 by 16 colour picture, loaded once
 * and drawn at every place that uses it. */
#define chrome_glyph ((const s16 *)0x8015da16u)     /* by character; ' ' for none */
#define chrome_width ((const s16 *)0x8015da8au)
#define CHROME_PICTURES 0x8013f820u                 /* 0x400 bytes each, from '0' */
#define CHROME_SPACE 10
#define CHROME_SIZE 16

#define glyph scratch_word
#define later D_8009870A

static void load_chrome_glyph(u32 picture) {
    draw_command(0xfd180000u, picture);
    draw_command(0xf5180000u, 0x07010040u);
    load_sync();
    draw_command(0xf3000000u, 0x070ff100u);
    pipe_sync();
    draw_command(0xf5180800u, 0x00010040u);
    draw_command(0xf2000000u, 0x0003c03cu);
}

/* Copies the string and finds each left edge from the start of the line. */
static s32 measure_chrome(const u8 *text) {
    s32 width = 0;
    for (counter = 0; text[counter] != 0; ++counter) {
        const u8 code = text[counter];
        line_codes[counter] = code;
        line_left[counter] = (s16)width;
        width = (s16)(width + (code == ' ' ? CHROME_SPACE : chrome_width[code]));
    }
    line_codes[counter] = 0;
    return width;
}

__attribute__((noinline, section(".recomp_patch")))
void func_8004CCB4(s32 string, s32 x, s32 y, s32 centered) {
    const u8 *const text = (const u8 *)string;
    const s32 top = (s16)y;
    pipe_sync();
    draw_command(0xba000c02u, 0);           /* no texture filter */
    set_palette_mode(0);
    draw_command(0xba001301u, 0);           /* no perspective */
    set_render_mode(0x0c1841c8u);
    set_combine(0xfffcf238u);
    draw_command(0xbb000001u, 0xffffffffu);

    const s32 width = measure_chrome(text);
    const s32 start = (s16)centered != 0 ? (s16)x - (width >> 1) : (s16)x;
    for (counter = 0; text[counter] != 0; ++counter)
        line_left[counter] = (s16)(line_left[counter] + start);

    counter = 0;
    for (u16 code; (code = line_codes[counter]) != 0;) {
        if (code == ' ') {
            ++counter;
            continue;
        }
        glyph = chrome_glyph[code];
        if (glyph == ' ') {
            ++counter;
            continue;
        }
        glyph = (glyph - '0') * 0x400;
        load_chrome_glyph(CHROME_PICTURES + (u32)glyph);
        const s32 left = line_left[counter];
        ++counter;
        draw_glyph(left, top, CHROME_SIZE, CHROME_SIZE, 0);
        for (later = counter; line_codes[later] != 0; ++later) {
            if (line_codes[later] != code) continue;
            draw_glyph(line_left[later], top, CHROME_SIZE, CHROME_SIZE, 0);
            line_codes[later] = ' ';
        }
    }
}

/* The small font, one 10 by 8 column per character of a picture that the
 * caller has loaded. Missing characters leave a space. */
#define small_glyph ((const s16 *)0x8015db66u)      /* by character; -1 for none */
#define small_width ((const s16 *)0x8015db40u)      /* by glyph */
#define SMALL_SPACE 51
#define SMALL_SPACE_WIDTH 7

__attribute__((noinline, section(".recomp_patch")))
void func_8004D468(s32 string, s32 x, s32 y, s32 centered) {
    const u8 *const text = (const u8 *)string;
    const s32 top = (s16)y;
    s32 left = (s16)x, width = 0, length = 0;
    for (; text[length] != 0; ++length) {
        s32 code = SMALL_SPACE;
        if (text[length] == ' ') {
            width = (s16)(width + SMALL_SPACE_WIDTH);
        } else {
            code = small_glyph[text[length]];
            if (code < 0) code = SMALL_SPACE;
            width = (s16)(width + small_width[code]);
        }
        line_glyphs[length] = (s16)code;
    }
    line_glyphs[length] = LINE_END;
    if ((s16)centered != 0) left = (s16)(left - (width >> 1));

    for (s32 i = 0; line_glyphs[i] != LINE_END; ++i) {
        const s32 code = line_glyphs[i];
        if (code != SMALL_SPACE) draw_glyph(left, top, 10, 8, code * 10);
        left = (s16)(left + small_width[code]);
    }
    pipe_sync();
}

/* The font of the item plates, 8 by 8. It covers the characters from ' ' on
 * and grows brighter from left to right. The original divides by the length,
 * so an empty string stops the console. */
#define plate_width ((const s16 *)0x801e9f38u)
#define line_width row
#define line_shade row
#define plate_glyph D_80098730
#define PLATE_DARK 0xa00000             /* 160, with 16 fraction bits */
#define PLATE_BRIGHTER 0x600000         /* added over the whole line */

__attribute__((noinline, section(".recomp_patch")))
void func_8004D734(s32 string, s32 x, s32 y, s32 centered) {
    const u8 *const text = (const u8 *)string;
    const s32 top = (s16)y;
    s32 left = (s16)x;
    line_width = 0;
    counter = 0;
    while ((plate_glyph = text[counter]) != 0) {
        plate_glyph = (s16)(plate_glyph - ' ');
        line_width = (s16)(line_width + plate_width[plate_glyph]);
        line_glyphs[counter] = plate_glyph;
        ++counter;
    }
    line_glyphs[counter] = LINE_END;
    if ((s16)centered != 0) left = (s16)(left - (line_width >> 1));

    const s32 step = PLATE_BRIGHTER / counter;
    s32 shade = PLATE_DARK;
    counter = 0;
    for (;;) {
        plate_glyph = line_glyphs[counter];
        ++counter;
        if (plate_glyph == LINE_END) break;
        line_shade = (s16)(shade >> 16);
        const u32 level = (u32)line_shade & 0xff;
        pipe_sync();
        draw_command(0xfa000000u,
                     level << 24 | level << 16 | level << 8 | ((u32)menu_state.transition & 0xff));
        if (plate_glyph != 0) draw_glyph(left, top, 8, 8, plate_glyph * 8);
        shade += step;
        left = (s16)(left + plate_width[plate_glyph]);
    }
    pipe_sync();
}

/* Writes a number with a fixed count of digits. With trim, leading zeros are
 * left out. The first digit counts up past '9' when the number needs more
 * digits. 100000 does not fit the table, so six or seven digits give wrong
 * text, and with eight a number that is not negative never ends. No caller asks
 * for more than five. */
__attribute__((noinline, section(".recomp_patch")))
void func_8004DB08(s32 value, s32 digits, s32 trim) {
    s32 rest = (s16)value, place = (s16)((s16)digits - 1), length = 0;
    s32 trimming = (s8)trim;
    if (place < 0) {
        text_buffer[0] = 0;
        return;
    }
    if (place > PLACE_MAX) place = PLACE_MAX;
    for (s32 i = 0; i < place; ++i) text_buffer[i] = '0';
    for (; place > 0; --place) {
        while (rest >= powers_of_ten[place]) {
            rest = (s16)(rest - powers_of_ten[place]);
            ++text_buffer[length];
        }
        if (trimming != 0 && text_buffer[length] == '0') continue;
        ++length;
        trimming = 0;
    }
    text_buffer[length] = (u8)(rest + '0');
    text_buffer[length + 1] = 0;
}
