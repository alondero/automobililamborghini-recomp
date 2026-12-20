#include "lambo_analog_throttle.h"
#include "lambo_analog_brake.h"
#include "lambo_steering.h"
extern "C" void lambo_slip_rumble_observe(std::uint8_t*);

// Guest source calls this on the game thread. Input publication remains atomic;
// steering publication retains its existing mutex. No guest state is touched.
extern "C" std::uint32_t lambo_vehicle_input_snapshot(std::uint32_t port, std::uint32_t kind) {
    if (kind == 0) return lambo::analog_throttle::guest_snapshot(port);
    if (kind == 1) return lambo::analog_brake::guest_snapshot(port);
    if (kind == 2) return lambo::steering::guest_settings_bits(lambo::steering::current());
    if (kind == 3) {
        // The guest passes the raw signed stick byte in bits 8-15, direct mode in
        // bit 16 and the frame-advance phase in bit 17 because the query ABI exposes
        // one packed value plus the kind. Direct mode bypasses the exponent but keeps
        // sensitivity gain. Shaping and smoothing stay host-side so the MIPS patch
        // does not need libm or mutable guest data.
        return static_cast<std::uint32_t>(
            lambo::steering::transform_guest_query(port, lambo::steering::current()));
    }
    return 0;
}

// Diagnostics and post-physics feedback stay on the game thread. This adapter cannot modify demand,
// accumulators or latches; guest source has already committed those values.
extern "C" void lambo_vehicle_observe_native(std::uint8_t* rdram, std::uint32_t kind,
                                             std::int32_t authored, std::uint32_t snapshot) {
    if (kind == 3) lambo_slip_rumble_observe(rdram);
    else if (kind == 0) lambo_analog_throttle_observe(rdram, snapshot);
    else if (kind == 1) lambo_analog_brake_observe(rdram, snapshot);
    else if (kind == 2) lambo_steering_observe(rdram, authored, snapshot);
}
