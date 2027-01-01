#ifndef LAMBO_RACE_FIELD_H
#define LAMBO_RACE_FIELD_H
#include <stddef.h>
#include <stdint.h>
#define LAMBO_FIELD_BASE UINT32_C(0x80900000)
#define LAMBO_FIELD_SIZE UINT32_C(0x24000)
#define LAMBO_FIELD_ROSTER UINT32_C(0x80901000)
#define LAMBO_FIELD_BODIES UINT32_C(0x80901100)
#define LAMBO_FIELD_POINTS UINT32_C(0x80901200)
#define LAMBO_FIELD_RANKS UINT32_C(0x80901300)
#define LAMBO_FIELD_AI UINT32_C(0x80902000)

// Guest layout schema of the records at LAMBO_FIELD_AI, one per channel from 1.
// Use it like LamboVehicleRecord; guest/race_records.h has the full record.
typedef struct LamboRacerRecord {
    int16_t active;
    int16_t status; // 0 while the car races, 1 when it finished
    int16_t rank;   // now
    int16_t place;  // when it finished
    int16_t lap;    // from 1
    int16_t checkpoint_lap; // 0 before the first crossing of the line
    int16_t route;
    int16_t waypoint;
    uint8_t unknown_10[0x10];
    float progress; // percent of a lap, plus 100 for each checkpoint_lap
    uint8_t unknown_24[4];
    int16_t in_tunnel;
    uint8_t unknown_2a[8];
    int16_t wander_ticks;   // random at the start of a race
    int16_t wander_step;    // random at the start of a race
    uint8_t unknown_36[0x0E];
    int16_t pace_whole;
    uint8_t unknown_46[0x0A];
    int16_t pit_view; // nonzero while the pit camera is on
    uint8_t unknown_52[6];
    float fuel; // percent
    uint8_t unknown_5c[0x28];
} LamboRacerRecord;
#define LAMBO_RACER_COUNT 17 // channel 0 is not used
#define LAMBO_RACER_FIELD(channel, field) \
    (LAMBO_FIELD_AI + (uint32_t)(channel) * (uint32_t)sizeof(LamboRacerRecord) + \
     (uint32_t)offsetof(LamboRacerRecord, field))
#ifdef __cplusplus
static_assert(sizeof(LamboRacerRecord) == 0x84, "racer stride");
static_assert(offsetof(LamboRacerRecord, status) == 0x02, "racer status offset");
static_assert(offsetof(LamboRacerRecord, waypoint) == 0x0e, "racer waypoint offset");
static_assert(offsetof(LamboRacerRecord, progress) == 0x20, "racer progress offset");
static_assert(offsetof(LamboRacerRecord, in_tunnel) == 0x28, "racer tunnel offset");
static_assert(offsetof(LamboRacerRecord, wander_ticks) == 0x32, "racer wander offset");
static_assert(offsetof(LamboRacerRecord, fuel) == 0x58, "racer fuel offset");
static_assert(offsetof(LamboRacerRecord, pace_whole) == 0x44, "racer pace offset");
static_assert(offsetof(LamboRacerRecord, pit_view) == 0x50, "racer pit view offset");
#else
_Static_assert(sizeof(LamboRacerRecord) == 0x84, "racer stride");
_Static_assert(offsetof(LamboRacerRecord, status) == 0x02, "racer status offset");
_Static_assert(offsetof(LamboRacerRecord, pace_whole) == 0x44, "racer pace offset");
_Static_assert(offsetof(LamboRacerRecord, pit_view) == 0x50, "racer pit view offset");
#endif
#endif
