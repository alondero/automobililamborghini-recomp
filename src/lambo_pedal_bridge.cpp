#include "lambo_pedal_bridge.h"

#include "recomp.h"

#include "lambo_input_quantize.h"
#include "lambo_vehicle.h"

namespace lambo::pedal_bridge {

void PedalBridge::publish(unsigned port, bool analog_mode, float effective_value) {
    if (port >= kPortCount) return;
    const uint32_t packed = analog_mode
        ? kAnalogEnabled | static_cast<uint32_t>(lambo::input::quantize_normalized(effective_value))
        : 0u;
    ports_[port].store(packed, std::memory_order_release);
}

void PedalBridge::set_probe(bool enabled) {
    for (auto& frame : probe_frames_) frame.store(0, std::memory_order_relaxed);
    probe_enabled_.store(enabled, std::memory_order_release);
}

bool PedalBridge::sample(unsigned port, float& effective_value) const {
    effective_value = 0.0f;
    if (port >= kPortCount) return false;
    const uint32_t packed = ports_[port].load(std::memory_order_acquire);
    if ((packed & kAnalogEnabled) == 0) return false;
    effective_value = static_cast<float>(packed & kValueMask) /
                      static_cast<float>(UINT16_MAX);
    return true;
}

uint32_t PedalBridge::guest_snapshot(unsigned port) const {
    if (port >= kPortCount) return 0;
    return ports_[port].load(std::memory_order_acquire) |
        (probe_enabled_.load(std::memory_order_acquire) ? kProbeEnabled : 0u);
}

unsigned PedalBridge::next_probe_frame(unsigned port) {
    if (port >= kPortCount) return 0;
    return probe_frames_[port].fetch_add(1, std::memory_order_relaxed) + 1;
}

int current_channel(uint8_t* rdram) {
    return static_cast<int16_t>(MEM_H(0, (gpr)(int32_t)kCurrentChannelAddress));
}

int current_vehicle(uint8_t* rdram) {
    return static_cast<int16_t>(MEM_H(0, (gpr)(int32_t)LAMBO_GUEST_CURRENT_VEHICLE_ADDR));
}

bool selected_pad_override(uint8_t* rdram, unsigned port, uint16_t button_mask) {
    const uint32_t pad = static_cast<uint32_t>(MEM_W(0, (gpr)(int32_t)kSelectedPadPointerAddress));
    return pad == kSelectedPadBaseAddress + port * kSelectedPadStride &&
        (MEM_HU(0, (gpr)(int32_t)pad) & button_mask) != 0;
}

uint32_t vehicle_field_address(int vehicle, uint32_t offset) {
    return LAMBO_VEHICLE_BASE + static_cast<uint32_t>(vehicle) * sizeof(LamboVehicleRecord) + offset;
}

} // namespace lambo::pedal_bridge
