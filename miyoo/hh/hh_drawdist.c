/* hh_drawdist.c: see hh_drawdist.h. tests/test_miyoo_enhance.cpp compares every function with the desktop's. */
#include <stdlib.h>
#include "hh_drawdist.h"
#include "hh_xram.h"

#define RADIUS_TABLE   0x80088FD0u /* float [6 circuits][5 player counts] */
#define TRACK_HEADER   0x80098238u /* +4 the visibility rows, +8 their end */
#define CAMERA_SEGMENT 0x800BF1CCu
#define VISIBILITY     0x800CE678u
#define SEGMENTS       0x800BF1D0u /* 64-byte records, +4 the road's display list */
#define CIRCUIT        0x800CE794u
#define ROW_SLOTS      10
#define MAX_SEGMENTS   200
#define LAST_DRAWN     20u         /* the drawn-segment list has 21 slots */
#define NO_LIMIT       1e9f
#define FAR_PLANE      0x8008D6E0u /* float, in 1/100 of the radii's unit; read when the next frame's lens is built */
#define FAR_AUTHORED   550.0f
#define FAR_UNLIMITED  4.0f        /* times that: past the far side of the circuits, where the fog hides all anyway */

/* The authored radii come from the player's cartridge image: the table in N64 RAM holds what the last frame wrote, and
 * the executable may hold no ROM data (miyoo/tools/leak_scan.py). */
extern const uint8_t *hh_rom; /* hh_boot.c: the whole image, in cartridge order */
#define ROM_OFFSET(a) ((a) - 0x80000400u + 0x1000u) /* the first megabyte is loaded at the entry point */
static float authored_radius(int index)
{
    const uint8_t *p = hh_rom + ROM_OFFSET(RADIUS_TABLE) + index * 4;
    union { float f; uint32_t u; } radius;
    radius.u = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    return radius.f;
}

/* Rebuilt at slot 0 of every walk, so a save state may keep them or not. */
static int enlarged, row_length = -1; /* -1: the game's own row */
static int16_t row[MAX_SEGMENTS];

float hh_drawdist_setting(const char *text)
{
    char *end;
    float scale;
    if (text == NULL || text[0] == 0)
        return 1.0f;
    scale = strtof(text, &end);
    if (*end != 0 || !(scale >= 0.0f) || (scale > 0.0f && scale < 1.0f))
        return 1.0f;
    return scale > 10.0f ? 10.0f : scale;
}

void hh_drawdist_begin(float scale)
{
    int i;
    enlarged = scale != 1.0f;
    row_length = -1;
    for (i = 0; i < 6 * 5; i++) {
        union { float f; uint32_t u; } radius;
        radius.f = scale <= 0.0f ? NO_LIMIT : authored_radius(i) * scale;
        hh_wr32(RADIUS_TABLE + (uint32_t)i * 4, radius.u);
    }
}

void hh_drawdist_far_plane(float scale)
{
    union { float f; uint32_t u; } plane;
    plane.f = FAR_AUTHORED * (scale <= 0.0f || scale > FAR_UNLIMITED ? FAR_UNLIMITED : scale);
    hh_wr32(FAR_PLANE, plane.u);
}

static int in_ram(uint32_t a) { return a >= 0x80000000u && a < 0x80800000u; }

/* The camera segment's own ten entries, then every other segment that has a road. Anything unexpected: the game's row. */
static void build_row(void)
{
    const uint32_t header = hh_rd32(TRACK_HEADER), rows = hh_rd32(VISIBILITY), segments = hh_rd32(SEGMENTS);
    const int circuit = (int16_t)hh_rd16(CIRCUIT), camera = (int16_t)hh_rd16(CAMERA_SEGMENT);
    uint8_t listed[MAX_SEGMENTS] = { 0 };
    uint32_t end;
    int count, i, n = 0;
    row_length = -1;
    if (circuit < 0 || circuit > 2 || !in_ram(header) || !in_ram(rows) || !in_ram(segments) || hh_rd32(header + 4) != rows)
        return;
    end = hh_rd32(header + 8);
    if (!in_ram(end) || end <= rows || (end - rows) % (ROW_SLOTS * 2) != 0)
        return;
    count = (int)((end - rows) / (ROW_SLOTS * 2));
    if (count < 2 || count > MAX_SEGMENTS || camera < 0 || camera >= count)
        return;
    listed[camera] = 1;
    for (i = 0; i < ROW_SLOTS; i++) {
        const int segment = (int16_t)hh_rd16(rows + (uint32_t)(camera * ROW_SLOTS + i) * 2);
        if (segment < 0 || segment >= count || listed[segment])
            continue;
        listed[segment] = 1;
        row[n++] = (int16_t)segment;
    }
    for (i = 0; i < count; i++)
        if (!listed[i] && in_ram(hh_rd32(segments + (uint32_t)i * 64 + 4)))
            row[n++] = (int16_t)i;
    row_length = n;
}

int32_t hh_drawdist_row_entry(int32_t authored, int32_t slot)
{
    if (!enlarged)
        return authored;
    if (slot == 0)
        build_row();
    if (row_length < 0)
        return authored;
    return slot >= 0 && slot < row_length ? row[slot] : -1;
}

int hh_drawdist_row_more(int authored, int32_t next_slot)
{
    return !enlarged || row_length < 0 ? authored : next_slot < row_length;
}

/* What does not fit collapses onto the last slot, which the list's terminator then takes. */
uint32_t hh_drawdist_drawn_slot(uint32_t count)
{
    return enlarged && (int32_t)count > (int32_t)LAST_DRAWN ? LAST_DRAWN : count;
}
