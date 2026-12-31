#ifndef LAMBO_TRACK_H
#define LAMBO_TRACK_H

#include <stddef.h>
#include <stdint.h>

// Guest layout schema of a circuit's data, not a host view of RDRAM: use
// offsetof with MEM_H/MEM_W, as with lambo_vehicle.h. guest/race_world.h has the
// full records; tests/test_guest_globals.py compares the two.
#define LAMBO_GUEST_TRACK_HEADER_ADDR UINT32_C(0x80098238) // pointer to the header
#define LAMBO_START_RECORDS 16 // 8 forward, then 8 in reverse
#define LAMBO_REVERSE_START_RECORDS 8
#define LAMBO_SKY_ROWS 2
#define LAMBO_SKY_TILES 8

typedef struct LamboStartRecord {
    int32_t x;
    int32_t y;
    int32_t z;
    int32_t heading; // degrees
    uint8_t unknown_10[4];
    int32_t route; // of the course; in the table of all circuits' routes
    uint8_t unknown_18[4];
} LamboStartRecord;

// Light, sun and fog: the first in the open, the third with three or four players.
typedef struct LamboEnvironment {
    uint8_t unknown_00[0x12];
    int16_t near_fog;
    int16_t far_fog;
    uint8_t fog_color[3];
    uint8_t unknown_19[3];
} LamboEnvironment;

typedef struct LamboTrackHeader {
    uint32_t segments;
    uint32_t visibility; // ends where the waypoints start
    uint32_t waypoints;
    uint32_t sectors;
    uint32_t vertices;
    LamboStartRecord starts[LAMBO_START_RECORDS];
    LamboEnvironment environments[4];
    uint8_t unknown_244[0x10];
    uint32_t sky_textures[LAMBO_SKY_ROWS][LAMBO_SKY_TILES];
} LamboTrackHeader;

typedef struct LamboVisibilityRow {
    int16_t segment[10];
} LamboVisibilityRow;

typedef struct LamboTrackSegment {
    uint8_t unknown_00[4];
    uint32_t road;
    uint8_t unknown_08[0x38];
} LamboTrackSegment;

#ifdef __cplusplus
#define LAMBO_LAYOUT_ASSERT static_assert
#else
#define LAMBO_LAYOUT_ASSERT _Static_assert
#endif
LAMBO_LAYOUT_ASSERT(sizeof(LamboStartRecord) == 0x1C, "start record stride");
LAMBO_LAYOUT_ASSERT(sizeof(LamboEnvironment) == 0x1C, "environment stride");
LAMBO_LAYOUT_ASSERT(offsetof(LamboTrackHeader, environments) == 0x1D4, "environments offset");
LAMBO_LAYOUT_ASSERT(sizeof(LamboTrackHeader) == 0x294, "track header size");
LAMBO_LAYOUT_ASSERT(offsetof(LamboTrackHeader, starts) == 0x14, "starts offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboTrackHeader, sky_textures) == 0x254, "sky offset");
LAMBO_LAYOUT_ASSERT(sizeof(LamboVisibilityRow) == 0x14, "visibility row stride");
LAMBO_LAYOUT_ASSERT(sizeof(LamboTrackSegment) == 0x40, "segment stride");
#undef LAMBO_LAYOUT_ASSERT
#endif
