#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "lambo_showroom.h"
#include "lambo_vehicle.h"
#include "recomp.h"
#include "rt64_extended_gbi.h"

extern "C" void lambo_interpolation_object_begin(uint8_t*, uint32_t);
extern "C" void lambo_interpolation_lamp_begin(uint8_t*, uint32_t);
extern "C" void lambo_interpolation_object_end(uint8_t*);

static void require(bool value, const char* message) {
    if (!value) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

int main() {
    std::vector<uint8_t> memory(0x924000);
    auto* rdram = memory.data();
    auto word = [&](uint32_t address) -> int32_t& {
        return MEM_W(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    auto halfword = [&](uint32_t address) -> int16_t& {
        return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    auto tag = [&](uint32_t object, bool car = false, bool lamp = false) {
        MEM_H(0, static_cast<gpr>(static_cast<int32_t>(0x80910000u + object * 0x10Cu))) = car ? 8 : 0;
        word(0x800A39CC) = static_cast<int32_t>(0x80400000);
        (lamp ? lambo_interpolation_lamp_begin : lambo_interpolation_object_begin)(rdram, object);
        const uint32_t id = word(0x8040000C);
        const uint32_t flags = word(0x80400010);
        require(((flags >> 13) & 3) == G_EX_COMPONENT_SKIP,
            "Rigid meshes must not morph when draw topology changes");
        require(((flags >> 17) & 3) == (car ? G_EX_ORDER_LINEAR : G_EX_ORDER_AUTO),
            "Car wheels need ordinal identity; scenery needs automatic ordering");
        lambo_interpolation_object_end(rdram);
        require(static_cast<uint32_t>(word(0x800A39CC)) == 0x80400020,
            "Object group must balance its push and pop");
        return id;
    };
    halfword(0x800CE6A6u) = 1;
    const auto body = tag(1, true);
    const auto wheel = tag(2);
    require(body != wheel && body != G_EX_ID_AUTO && body != G_EX_ID_IGNORE,
        "Separate render objects need distinct explicit identities");
    require(tag(2) == wheel && tag(1, true) == body,
        "Culling and draw-order changes must preserve object identity");
    const auto lamp = tag(1, true, true);
    require(lamp != body && lamp != wheel && lamp != tag(4, true, true),
        "Each car's brake lamp needs an identity of its own");
    require((lamp & 0xFFF00000u) == 0x10000000u && (lamp & 0xFFFFu) == 1,
        "RT shadows read the car's number from the brake lamp's identity");
    std::vector<uint32_t> viewport_ids;
    for (int16_t viewport = 1; viewport <= 4; ++viewport) {
        halfword(0x800CE6A6u) = viewport;
        halfword(0x80098732u) = 0;
        const auto id = tag(1, true);
        for (auto previous_id : viewport_ids) {
            require(id != previous_id,
                "All four split-screen views must have distinct identities");
        }
        viewport_ids.push_back(id);
        const auto lamp_id = tag(1, true, true);
        for (auto previous_id : viewport_ids) {
            require(lamp_id != previous_id,
                "A brake lamp must not share an identity with a car in any view");
        }
        viewport_ids.push_back(lamp_id);
        for (int16_t lap = 1; lap <= 30; ++lap) {
            halfword(0x80098732u) = lap;
            require(tag(1, true) == id,
                "Crossing the start line must not change the car's interpolation identity");
            require(tag(2) != id,
                "Lap transitions must preserve scenery/car identity separation");
        }
    }
    // The showroom's car has no racing flag. Its parts are marked for reflections like a racing car's.
    constexpr uint32_t kCar = 0x80000u;
    halfword(0x80910000u + offsetof(LamboVehicleRecord, parent_object)) = -1;
    const auto shown = [&](uint32_t object, int16_t flags, int16_t parent) {
        const uint32_t record = 0x80910000u + object * 0x10Cu;
        halfword(record) = flags;
        halfword(record + uint32_t(offsetof(LamboVehicleRecord, parent_object))) = parent;
        word(0x800A39CC) = static_cast<int32_t>(0x80400000);
        lambo_interpolation_object_begin(rdram, object);
        return (static_cast<uint32_t>(word(0x8040000C)) & kCar) != 0;
    };
    require(!shown(0, 1, -1) && !shown(1, 4, 0), "an object in the original menu is no car");
    lambo::showroom::screen_open = true;
    require(shown(0, 1, -1) && shown(1, 4, 0), "the showroom's car and its windows reflect");
    std::cout << "Interpolation object identities survive draw reordering\n";
}
