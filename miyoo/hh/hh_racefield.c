/* hh_racefield.c: see hh_racefield.h. tests/test_miyoo_enhance.cpp compares every function with the desktop's. */
#include <stdlib.h>
#include "hh_racefield.h"
#include "hh_xram.h"

#define FIELD_COUNT    0x800CE7ACu
#define RACE_MODE      0x800CE6B4u /* 1 to 3: the modes with computer cars that may be resized */
#define ROUND          0x800CE6BAu
#define PLAYERS        0x800CE6A4u
#define MODEL_CURSOR   0x800CE7E8u
#define GRID_DIRECTION 0x800CE7A8u
#define TRACK_HEADER   0x80098238u
#define ROSTER         0x80901000u
#define META           0x80901400u /* +0 cars, +2 race mode, +4 the track header, +8 restarting */
#define GRID           0x80903000u /* a copy of the track header */
#define DIGITS         0x80904000u
#define HUD_FONT       0x8013F820u
#define RECORD         28u
#define TURN_AT        12u

static int half(uint32_t a) { return (int16_t)hh_rd16(a); }
static int32_t word(uint32_t a) { return (int32_t)hh_rd32(a); }

static int resizable(void)
{
    const int mode = half(RACE_MODE);
    return half(PLAYERS) == 1 && mode >= 1 && mode <= 3;
}

static int customized(void)
{
    const int n = half(META);
    return n != HH_FIELD_STOCK && n >= 2 && n <= 16;
}

static void copy_words(uint32_t to, uint32_t from, uint32_t bytes)
{
    uint32_t i;
    for (i = 0; i < bytes; i += 4)
        hh_wr32(to + i, hh_rd32(from + i));
}

int hh_field_setting(const char *text)
{
    char *end;
    long n;
    if (text == NULL || text[0] == 0)
        return HH_FIELD_STOCK;
    n = strtol(text, &end, 10);
    return *end != 0 || n < 2 || n > 16 ? HH_FIELD_STOCK : (int)n;
}

void hh_field_prepare(void)
{
    if (!resizable())
        hh_wr16(META, HH_FIELD_STOCK);
}

void hh_field_count(int cars)
{
    const int mode = half(RACE_MODE), round = half(ROUND);
    int goes_on, n;
    if (!resizable()) {
        hh_wr16(META, HH_FIELD_STOCK);
        return;
    }
    goes_on = (mode == 3 && (round > 1 || half(META + 8) != 0)) || (mode == 1 && round > 0);
    n = goes_on && half(META + 2) == mode ? half(META) : cars;
    hh_wr16(META + 8, 0);
    if (n < 2 || n > 16)
        n = HH_FIELD_STOCK;
    hh_wr16(META, (uint16_t)n);
    hh_wr16(META + 2, (uint16_t)mode);
    hh_wr16(FIELD_COUNT, (uint16_t)n);
}

/* The eight models from the player's on, then the same in their next colour. */
int hh_field_roster(void)
{
    const int player = half(MODEL_CURSOR);
    int i;
    if (!customized() || player < 0 || player >= 24)
        return 0;
    for (i = 0; i < half(FIELD_COUNT); i++)
        hh_wr16(ROSTER + (uint32_t)i * 2, (uint16_t)(((player / 3 + i) % 8) * 3 + (player % 3 + i / 8) % 3));
    return 1;
}

/* The grid code reads its start records through the track header: it gets a copy while the cars are placed. */
void hh_field_grid_begin(void)
{
    uint32_t original;
    if (!customized())
        return;
    original = hh_rd32(TRACK_HEADER);
    hh_wr32(META + 4, original);
    copy_words(GRID, original, 0x400);
    hh_wr32(TRACK_HEADER, GRID);
}

/* A field of more than eight shares the four authored rows' length: each lane is interpolated on its own, and the
 * road is never extrapolated past the authored starting area. */
int hh_field_start_record(int entrant, int authored)
{
    static const uint32_t fields[4] = { 0, 4, 8, TURN_AT };
    const int direction = half(GRID_DIRECTION) ? 8 : 0;
    const int rows = (half(FIELD_COUNT) + 1) / 2;
    const int denominator = rows > 4 ? rows - 1 : 1;
    const int numerator = rows > 4 ? (entrant / 2) * 3 : entrant / 2;
    const int row = numerator / denominator, rest = numerator % denominator;
    uint32_t source, target;
    int i;
    if (!customized())
        return authored;
    source = hh_rd32(META + 4) + 0x14u + (uint32_t)(direction + row * 2 + (entrant & 1)) * RECORD;
    target = GRID + 0x14u + (uint32_t)direction * RECORD;
    copy_words(target, source, RECORD);
    for (i = 0; rest != 0 && i < 4; i++) {
        int32_t delta = word(source + 2 * RECORD + fields[i]) - word(source + fields[i]);
        if (fields[i] == TURN_AT) { /* degrees: the short way round */
            if (delta > 180) delta -= 360;
            if (delta < -180) delta += 360;
        }
        hh_wr32(target + fields[i], (uint32_t)(word(target + fields[i]) + delta * rest / denominator));
    }
    return direction;
}

void hh_field_grid_end(void)
{
    if (customized())
        hh_wr32(TRACK_HEADER, hh_rd32(META + 4));
}

/* The pause menu's restart steps the championship round back first: round one again is not a new championship. */
void hh_field_restart(void)
{
    hh_wr16(META + 8, half(RACE_MODE) == 3 && half(META + 2) == 3);
}

/* The game has large pictures (24x24) of 1 to 6 only: the others are made from the small font (16x16), in gold. */
uint32_t hh_field_digit_texture(int digit, uint32_t original)
{
    uint32_t target, source, x, y;
    if (digit < 0 || digit > 9 || (digit >= 1 && digit <= 6))
        return original;
    target = DIGITS + (uint32_t)digit * 0x900u;
    source = HUD_FONT + (uint32_t)digit * 0x400u;
    for (y = 0; y < 24; y++)
        for (x = 0; x < 24; x++) {
            const uint32_t pixel = hh_rd32(source + (y * 2 / 3 * 16 + x * 2 / 3) * 4);
            const uint32_t shade = pixel >> 8 & 255u;
            hh_wr32(target + (y * 24 + x) * 4,
                    shade * 234 / 255 << 24 | shade * 223 / 255 << 16 | shade * 130 / 255 << 8 | (pixel & 255u));
        }
    return target;
}
