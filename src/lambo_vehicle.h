#ifndef LAMBO_VEHICLE_H
#define LAMBO_VEHICLE_H

#include <stddef.h>
#include <stdint.h>

// Guest layout schema, not a host view of RDRAM. Use offsetof with MEM_H/MEM_W:
// librecomp's word-swizzled RDRAM does not have native C struct byte order.
// Unknown fields deliberately remain unnamed. The fixed layout is a fragile
// bridge; source evidence and car behavior notes are in docs/CAR_DIFFERENCES.md.
#pragma pack(push, 1)
typedef struct LamboVehicleRecord {
    uint16_t flags;
    uint8_t unknown_02[6];
    uint32_t model;
    uint8_t unknown_0c[2];
    int16_t channel;
    uint8_t unknown_10[2];
    uint16_t category;
    float position[3];
    uint8_t unknown_20[0x20];
    float facing_x, facing_z;
    uint8_t unknown_48[0x10];
    int16_t parent_object;
    uint8_t unknown_5a[0x12];
    float velocity_x, velocity_y, velocity_z;
    uint8_t unknown_78[0x18];
    int32_t speed;
    uint8_t unknown_94[0x0A];
    int16_t engine_speed;
    float brake_demand;
    uint8_t unknown_a4[4];
    int16_t gear_state;
    int16_t throttle_demand;
    int16_t brake_latch;
    uint8_t unknown_ae[4];
    int16_t steering_demand;
    int16_t steering_accumulator;
    int16_t light; // the circuit's set of lights; odd in a tunnel
    uint8_t unknown_b8[0x18];
    float physics_scratch[4];
    uint8_t unknown_e0[0x2C];
} LamboVehicleRecord;
#pragma pack(pop)

// Relocated shared body pool; see docs/race-fields.md.
#define LAMBO_VEHICLE_CAPACITY 64
#define LAMBO_VEHICLE_BASE UINT32_C(0x80910000)
#define LAMBO_GUEST_CURRENT_VEHICLE_ADDR UINT32_C(0x80098398)
#define LAMBO_GUEST_GAME_STATE_ADDR UINT32_C(0x800CE6AC)
// USA configuration halfwords, game-thread owned; lambo_warp.c documents menu
// cursor semantics and docs/race-fields.md records the live field count.
#define LAMBO_GUEST_RACE_MODE_ADDR UINT32_C(0x800CE6B4)
#define LAMBO_GUEST_PLAYER_COUNT_ADDR UINT32_C(0x800CE6A4)
#define LAMBO_GUEST_FIELD_COUNT_ADDR UINT32_C(0x800CE7AC)
#define LAMBO_GUEST_MENU_TRACK_ADDR UINT32_C(0x800CE6C0)
#define LAMBO_GUEST_RACE_DIFFICULTY_ADDR UINT32_C(0x800CE79C)
#define LAMBO_GUEST_MENU_DIFFICULTY_ADDR UINT32_C(0x800CE7A4)
#define LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR UINT32_C(0x800CE7E8)
#define LAMBO_GUEST_PLAYER_MODEL_CURSOR_STRIDE UINT32_C(2)
#ifdef __cplusplus
#define LAMBO_LAYOUT_ASSERT static_assert
#else
#define LAMBO_LAYOUT_ASSERT _Static_assert
#endif
LAMBO_LAYOUT_ASSERT(sizeof(LamboVehicleRecord) == 0x10C, "vehicle stride");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, model) == 0x08, "model offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, channel) == 0x0E, "channel offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, category) == 0x12, "category offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, position) == 0x14, "position offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, facing_x) == 0x40, "facing offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, parent_object) == 0x58, "parent offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, velocity_x) == 0x6C, "velocity offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, speed) == 0x90, "speed offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, engine_speed) == 0x9E, "engine speed offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, brake_demand) == 0xA0, "brake offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, gear_state) == 0xA8, "gear offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, throttle_demand) == 0xAA, "throttle offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, brake_latch) == 0xAC, "latch offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, steering_demand) == 0xB2, "steering demand offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, steering_accumulator) == 0xB4, "steering offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, light) == 0xB6, "light offset");
LAMBO_LAYOUT_ASSERT(offsetof(LamboVehicleRecord, physics_scratch) == 0xD0, "scratch offset");
#undef LAMBO_LAYOUT_ASSERT
#endif
