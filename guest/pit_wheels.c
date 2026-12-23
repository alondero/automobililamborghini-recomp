#include "display_list.h"

/* Recovered USA pit scene helpers. Game thread.
 *   func_8006D6C0, func_8006D8A4  runtime 0x8006CAC0, 0x8006CCA4
 *   func_8006E26C, func_8006E450  runtime 0x8006D66C, 0x8006D850
 *     draw one wheel station of the car in the pits
 *   func_80070E48  runtime 0x80070248  start a channel's pit display
 * Evidence and contracts: docs/race-helpers-source.md. */

/* Wheel places of a vehicle category: four x, then four z. */
typedef struct {
    f32 x[4], z[4];
    u8 unknown_20[0x40];
} WheelPlaces;
_Static_assert(sizeof(WheelPlaces) == 0x60, "WheelPlaces stride");
#define wheel_places ((const WheelPlaces *)0x8013e310u)

#define NEAR_SIDE 0.01f     /* degrees */
#define FAR_SIDE 180.0f

void func_8006CEC8(s32 value, s32 far_side, s32 port);
void func_8006DA84(s32 value, s32 far_side, s32 port);

static void push_station(s32 port, s32 wheel, f32 degrees) {
    scratch_vehicle = (s16)vehicles[vehicle_of_channel[(u8)port + 1]].category;
    const WheelPlaces *places = &wheel_places[scratch_vehicle];
    func_80075278(matrix_at(matrix_index), places->x[wheel], 0.0f, places->z[wheel]);
    draw_command(PUSH_MATRIX, matrix_physical(matrix_index));
    matrix_index += 1;
    func_80076024(matrix_at(matrix_index), degrees, 0.0f, 1.0f, 0.0f);
    draw_command(MULTIPLY_MATRIX, matrix_physical(matrix_index));
    matrix_index += 1;
}

static void pop_station(void) {
    draw_command(0xbd000000u, 0);
}

__attribute__((section(".recomp_patch")))
void func_8006D6C0(s32 value, s32 port) {
    push_station(port, 1, NEAR_SIDE);
    func_8006CEC8(value, 0, (u8)port);
    pop_station();
}

__attribute__((section(".recomp_patch")))
void func_8006D8A4(s32 value, s32 port) {
    push_station(port, 0, FAR_SIDE);
    func_8006CEC8(value, 1, (u8)port);
    pop_station();
}

__attribute__((section(".recomp_patch")))
void func_8006E26C(s32 value, s32 port) {
    push_station(port, 2, NEAR_SIDE);
    func_8006DA84(value, 0, (u8)port);
    pop_station();
}

__attribute__((section(".recomp_patch")))
void func_8006E450(s32 value, s32 port) {
    push_station(port, 3, FAR_SIDE);
    func_8006DA84(value, 1, (u8)port);
    pop_station();
}

#define DISPLAY_RATE F64_AT(0x8008eb50u)
#define FUEL_SCALE F64_AT(0x8008eb58u)
#define frame_rate pit_table_word
#define per_channel(type, address, index) (*(type *)((address) + (u32)(index) * sizeof(type)))

static f32 unsigned_to_float(u32 value) {
    f32 result = (f32)(s32)value;
    if ((s32)value < 0) result += 4294967296.0f;
    return result;
}

__attribute__((section(".recomp_patch")))
void func_80070E48(s32 channel_argument) {
    const u32 channel = (u8)channel_argument;
    S32_AT(0x80229c84u) = 0;
    F32_AT(0x80229c8cu) = 0.5f;
    F32_AT(0x80229c94u) = (f32)(DISPLAY_RATE / (f64)unsigned_to_float(frame_rate));
    per_channel(s32, 0x8020fba0u, channel) = 0;
    per_channel(s32, 0x8020fba8u, channel) = 0;
    for (u32 i = 0; i < 4; ++i) {
        U8_AT(0x8020fb38u + channel * 4 + i) = 0;
        U8_AT(0x8020fb40u + channel * 4 + i) = '.';
    }
    for (u32 i = 0; i < 16; ++i) U8_AT(U32_AT(0x8020fc1cu + channel * 64 + i * 4) + 9) = 0;
    U8_AT(0x8020fbc8u + channel) = 0;
    U8_AT(0x8020fbd8u + channel) = 0;
    per_channel(s32, 0x8020fca4u, channel) = (s32)((f64)racers[now_channel].fuel * FUEL_SCALE);
    per_channel(s32, 0x8020fc9cu, channel) = 0;
    per_channel(s16, 0x80229cb0u, channel) = 0;
    per_channel(s32, 0x8008c340u, channel) = 0;
    per_channel(s32, 0x8008c348u, channel) = 0;
}
