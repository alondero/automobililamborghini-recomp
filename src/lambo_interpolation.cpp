#include <cstdint>

#include "recomp.h"
#include "lambo_showroom.h"
#include "lambo_vehicle.h"
#include "rt64_extended_gbi.h"

namespace {

void emit(uint8_t* rdram, const GfxCommand* commands, unsigned count) {
    const gpr cursor_address = static_cast<int32_t>(0x800A39CCu);
    gpr cursor = MEM_W(0, cursor_address);
    for (unsigned i = 0; i < count; ++i, cursor += 8) {
        MEM_W(0, cursor) = commands[i].values.word0;
        MEM_W(4, cursor) = commands[i].values.word1;
    }
    MEM_W(0, cursor_address) = cursor;
}

// Above the viewport and object numbers, so that RT shadows still read the car's number.
// The renderer makes such a group glow; see kEmissiveGroup in lambo_scene_effects.h.
constexpr uint32_t kLamp = 0x40000u;

// A car or its windows; see kCarGroup in lambo_car_paint.h. Not on the lamp: it has its own light.
constexpr uint32_t kCar = 0x80000u;

bool is_car(uint8_t* rdram, int object) {
    if (object < 0 || object >= LAMBO_VEHICLE_CAPACITY) return false;
    const gpr record = static_cast<int32_t>(LAMBO_VEHICLE_BASE + uint32_t(object) * sizeof(LamboVehicleRecord));
    // The showroom's car takes no part in a race, so the game does not flag it.
    if (lambo::showroom::active() && MEM_H(offsetof(LamboVehicleRecord, parent_object), record) < 0) return true;
    return (MEM_HU(offsetof(LamboVehicleRecord, flags), record) & 8u) != 0;
}

void begin_group(uint8_t* rdram, uint32_t object, uint32_t kind) {
    GfxCommand enable{};
    gEXEnable(&enable);
    emit(rdram, &enable, 1);

    // Car records (flag 8) submit body, then four wheels in a fixed order. Anonymous
    // matching can swap even stationary wheels after a pan and sustain that swap.
    // Other scene records contain variable scenery draws and still need AUTO.
    const gpr record = static_cast<int32_t>(LAMBO_VEHICLE_BASE + object * sizeof(LamboVehicleRecord));
    const uint32_t flags = MEM_HU(offsetof(LamboVehicleRecord, flags), record);
    const bool car = is_car(rdram, int(object));
    // A car's windows are an object of their own, at the place of the car.
    // The ghost of guest/ghost_car.c has no channel and keeps to its faint picture.
    const bool ghost = car && !lambo::showroom::active() && MEM_H(offsetof(LamboVehicleRecord, channel), record) == 0;
    if (kind == 0 && !ghost && (car || ((flags & 4u) && is_car(rdram, MEM_H(offsetof(LamboVehicleRecord, parent_object), record))))) kind |= kCar;
    // The frame builder iterates viewports 1..4 at 0x800CE6A6 (0x80004AA8 /
    // 0x80005124). 0x80098732 is the race lap high-water mark: using it here
    // drops every car's interpolation history when a player crosses the line.
    const uint32_t viewport = MEM_HU(0, static_cast<gpr>(static_cast<int32_t>(0x800CE6A6u)));
    const uint32_t id = 0x10000000u | kind | ((viewport & 3u) << 16) | (object & 0xFFFFu);
    GfxCommand group[2]{};
    gEXMatrixGroupDecomposed(group, id, G_EX_PUSH, 0,
        G_EX_COMPONENT_AUTO, G_EX_COMPONENT_AUTO, G_EX_COMPONENT_AUTO,
        G_EX_COMPONENT_AUTO, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP,
        G_EX_COMPONENT_AUTO, car ? G_EX_ORDER_LINEAR : G_EX_ORDER_AUTO, G_EX_EDIT_NONE,
        G_EX_COMPONENT_SKIP, G_EX_COMPONENT_AUTO);
    emit(rdram, group, 2);
}

}

extern "C" void lambo_interpolation_object_begin(uint8_t* rdram, uint32_t object) {
    begin_group(rdram, object, 0);
}

// The brake lamp exists only while the car brakes. RT64 drops the last frame of a group
// that changes in size, so in the car's own group the lamp would make the whole car jump.
extern "C" void lambo_interpolation_lamp_begin(uint8_t* rdram, uint32_t object) {
    begin_group(rdram, object, kLamp);
}

extern "C" void lambo_interpolation_object_end(uint8_t* rdram) {
    GfxCommand pop{};
    gEXPopMatrixGroup(&pop, 0);
    emit(rdram, &pop, 1);
}
