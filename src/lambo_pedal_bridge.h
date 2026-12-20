#ifndef LAMBO_PEDAL_BRIDGE_H
#define LAMBO_PEDAL_BRIDGE_H

#include <array>
#include <atomic>
#include <cstdint>

namespace lambo::pedal_bridge {

constexpr unsigned kPortCount = 4;
constexpr uint32_t kAnalogEnabled = 0x80000000u;
constexpr uint32_t kProbeEnabled = 0x40000000u;
constexpr uint32_t kValueMask = 0x0000FFFFu;
constexpr uint32_t kCurrentChannelAddress = 0x800CE6AAu;
constexpr uint32_t kSelectedPadPointerAddress = 0x800A39DCu;
constexpr uint32_t kSelectedPadBaseAddress = 0x800A39E0u;
constexpr uint32_t kSelectedPadStride = 6u;

class PedalBridge {
public:
    void publish(unsigned port, bool analog_mode, float effective_value);
    void set_probe(bool enabled);
    bool sample(unsigned port, float& effective_value) const;
    uint32_t guest_snapshot(unsigned port) const;
    unsigned next_probe_frame(unsigned port);

private:
    std::array<std::atomic<uint32_t>, kPortCount> ports_{};
    std::atomic<bool> probe_enabled_{false};
    std::array<std::atomic<unsigned>, kPortCount> probe_frames_{};
};

int current_channel(uint8_t* rdram);
int current_vehicle(uint8_t* rdram);
bool selected_pad_override(uint8_t* rdram, unsigned port, uint16_t button_mask);
uint32_t vehicle_field_address(int vehicle, uint32_t offset);

} // namespace lambo::pedal_bridge

#endif // LAMBO_PEDAL_BRIDGE_H
