#include "lambo_analog_brake.h"

#include <cstdint>
#include <cstring>

#include "recomp.h"
#include "lambo_log.h"
#include "lambo_pedal_bridge.h"
#include "lambo_vehicle.h"

// The compiled guest updater owns brake demand, latch and ramp history.
// This adapter publishes input and reads guest state only for diagnostics.
// See docs/vehicle-source.md for layout and game-thread timing.

namespace {

constexpr uint32_t kSpeedOffset = offsetof(LamboVehicleRecord, speed);
constexpr uint32_t kBrakeOffset = offsetof(LamboVehicleRecord, brake_demand);

lambo::pedal_bridge::PedalBridge& bridge() {
    static lambo::pedal_bridge::PedalBridge value;
    return value;
}

float bits_to_float(uint32_t bits) {
    static_assert(sizeof(float) == sizeof(uint32_t));
    float out;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

} // namespace

namespace lambo::analog_brake {

void publish(unsigned port, bool analog_mode, float effective_value) {
    bridge().publish(port, analog_mode, effective_value);
}

void set_probe(bool enabled) {
    bridge().set_probe(enabled);
}

bool sample(unsigned port, float& effective_value) {
    return bridge().sample(port, effective_value);
}

uint32_t guest_snapshot(unsigned port) {
    return bridge().guest_snapshot(port);
}

} // namespace lambo::analog_brake

// Read-only observer used by compiled guest source after its demand write.
extern "C" void lambo_analog_brake_observe(uint8_t* rdram, uint32_t packed) {
    using lambo::pedal_bridge::kAnalogEnabled;
    using lambo::pedal_bridge::kProbeEnabled;
    using lambo::pedal_bridge::kValueMask;
    const int channel = lambo::pedal_bridge::current_channel(rdram);
    if (channel < 1 || channel > 4) return;
    const unsigned port = static_cast<unsigned>(channel - 1);
    const int vehicle = lambo::pedal_bridge::current_vehicle(rdram);
    if (vehicle < 0) return;
    const bool analog_mode = (packed & kAnalogEnabled) != 0;
    const bool probing = (packed & kProbeEnabled) != 0;
    uint16_t normalized = analog_mode ? static_cast<uint16_t>(packed & kValueMask) : 0;
    if (lambo::pedal_bridge::selected_pad_override(rdram, port, 0x4000u)) normalized = UINT16_MAX;
    if (probing) {
        const unsigned frame = bridge().next_probe_frame(port);
        const gpr demand_addr = (gpr)(int32_t)lambo::pedal_bridge::vehicle_field_address(vehicle, kBrakeOffset);
        const float demand = bits_to_float(MEM_W(0, demand_addr));
        const int32_t speed = static_cast<int32_t>(MEM_W(0,
            (gpr)(int32_t)lambo::pedal_bridge::vehicle_field_address(vehicle, kSpeedOffset)));
        LAMBO_LOG_DEBUG("probe",
            "analog brake field: mode=%s port=%u channel=%d vehicle=%d frame=%u "
            "normalized=%u demand=%.1f speed=%d\n",
            analog_mode ? "analog" : "digital", port, channel, vehicle, frame,
            static_cast<unsigned>(normalized), static_cast<double>(demand), speed);
    }
}
