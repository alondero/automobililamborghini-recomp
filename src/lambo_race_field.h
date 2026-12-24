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
    uint8_t unknown_00[2];
    int16_t status; // 0 while the car races
    uint8_t unknown_04[0x40];
    int16_t pace_whole;
    uint8_t unknown_46[0x0A];
    int16_t pit_view; // nonzero while the pit camera is on
    uint8_t unknown_52[0x32];
} LamboRacerRecord;
#define LAMBO_RACER_FIELD(channel, field) \
    (LAMBO_FIELD_AI + (uint32_t)(channel) * (uint32_t)sizeof(LamboRacerRecord) + \
     (uint32_t)offsetof(LamboRacerRecord, field))
#ifdef __cplusplus
static_assert(sizeof(LamboRacerRecord) == 0x84, "racer stride");
static_assert(offsetof(LamboRacerRecord, status) == 0x02, "racer status offset");
static_assert(offsetof(LamboRacerRecord, pace_whole) == 0x44, "racer pace offset");
static_assert(offsetof(LamboRacerRecord, pit_view) == 0x50, "racer pit view offset");
#else
_Static_assert(sizeof(LamboRacerRecord) == 0x84, "racer stride");
_Static_assert(offsetof(LamboRacerRecord, status) == 0x02, "racer status offset");
_Static_assert(offsetof(LamboRacerRecord, pace_whole) == 0x44, "racer pace offset");
_Static_assert(offsetof(LamboRacerRecord, pit_view) == 0x50, "racer pit view offset");
#endif
#endif
