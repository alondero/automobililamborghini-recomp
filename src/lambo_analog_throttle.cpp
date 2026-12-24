#include "lambo_analog_throttle.h"

#include <array>
#include <atomic>
#include <cstdint>

#include "recomp.h"
#include "lambo_log.h"
#include "lambo_pedal_bridge.h"
#include "lambo_vehicle.h"
#include "lambo_race_field.h"

namespace {

constexpr uint32_t kSpeedOffset = offsetof(LamboVehicleRecord, speed);
constexpr uint32_t kThrottleOffset = offsetof(LamboVehicleRecord, throttle_demand);
constexpr uint32_t kLimitBase = LAMBO_RACER_FIELD(0, pace_whole);
constexpr uint32_t kLimitStride = sizeof(LamboRacerRecord);

lambo::pedal_bridge::PedalBridge& bridge() {
    static lambo::pedal_bridge::PedalBridge value;
    return value;
}

std::array<std::atomic<int>, lambo::analog_throttle::kPortCount> g_probe_last{
    std::atomic<int>{-1}, std::atomic<int>{-1}, std::atomic<int>{-1}, std::atomic<int>{-1}};

} // namespace

namespace lambo::analog_throttle {

void publish(unsigned port, bool analog_mode, float effective_value) {
    bridge().publish(port, analog_mode, effective_value);
}

void disconnect(unsigned port, bool analog_mode) {
    publish(port, analog_mode, 0.0f);
}

void set_probe(bool enabled) {
    for (auto& previous : g_probe_last) previous.store(-1, std::memory_order_relaxed);
    bridge().set_probe(enabled);
}

bool sample(unsigned port, float& effective_value) {
    return bridge().sample(port, effective_value);
}

uint32_t guest_snapshot(unsigned port) {
    return bridge().guest_snapshot(port);
}

} // namespace lambo::analog_throttle

// Read-only observer used by compiled guest source after its demand write.
extern "C" void lambo_analog_throttle_observe(uint8_t* rdram, uint32_t packed) {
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
    if (lambo::pedal_bridge::selected_pad_override(rdram, port, 0xA000u)) normalized = UINT16_MAX;
    const int16_t limit = static_cast<int16_t>(MEM_H(0,
        (gpr)(int32_t)(kLimitBase + static_cast<uint32_t>(channel) * kLimitStride)));
    const int16_t demand = static_cast<int16_t>(MEM_H(0,
        (gpr)(int32_t)lambo::pedal_bridge::vehicle_field_address(vehicle, kThrottleOffset)));
    if (probing) {
        const unsigned frame = bridge().next_probe_frame(port);
        const gpr speed_addr = (gpr)(int32_t)lambo::pedal_bridge::vehicle_field_address(vehicle, kSpeedOffset);
        const int32_t speed = static_cast<int32_t>(MEM_W(0, speed_addr));
        const int previous = g_probe_last[port].exchange(demand, std::memory_order_relaxed);
        if (previous == demand && frame % 60u != 0) return;
        LAMBO_LOG_DEBUG("probe",
            "analog throttle field: mode=%s port=%u channel=%d vehicle=%d frame=%u "
            "normalized=%u limit=%d demand=%d speed=%d\n",
            analog_mode ? "analog" : "digital", port, channel, vehicle, frame,
            static_cast<unsigned>(normalized), static_cast<int>(limit),
            static_cast<int>(demand), speed);
    }
}
