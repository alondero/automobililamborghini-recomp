#ifndef LAMBO_STEERING_H
#define LAMBO_STEERING_H

#include <cstdint>

// Opt-in steering response for player one (docs/steering.md). The settings act
// inside the compiled guest human steering updater (func_80019D20),
// and every default reproduces the authored game exactly:
//   - the native deadzone replaces the ROM's fixed 4-unit stick trim;
//   - direct mode replaces the slew-limited, speed-suppressed demand with the
//     selected response-curve entry for the current stick position.
namespace lambo::steering {

// The pad stick byte reaches +-80 at full deflection (N64_STICK_MAX in main.cpp).
constexpr int kStickMax = 80;
// The ROM subtracts this from |stick| before its curve lookup.
constexpr int kAuthoredDeadzone = 4;
// Largest native deadzone offered, in stick units.
constexpr int kMaxDeadzone = 20;
// Sensitivity gain scales full physical throw before the game sees it.
constexpr double kMinSensitivity = 0.25;
constexpr double kDefaultSensitivity = 1.0;
// Response exponents below one sharpen center response; values above one
// soften it. One is the authored linear input.
constexpr double kMinExponent = 0.5;
constexpr double kDefaultExponent = 1.0;
constexpr double kMaxExponent = 3.0;
// Largest index the ROM uses in either response curve (it caps the trimmed value).
constexpr int kCurveMaxIndex = 61;

struct Settings {
    bool direct{false};                          // bypass the ROM's slew limit and speed suppression
    int native_deadzone{kAuthoredDeadzone};      // [0, kMaxDeadzone] stick units trimmed by the ROM
    double sensitivity{kDefaultSensitivity};     // [kMinSensitivity, 1.0] input gain
    double response_exponent{kDefaultExponent};  // [kMinExponent, kMaxExponent] input exponent
    bool operator==(const Settings&) const = default;
};

// Clamp every field into its documented range.
Settings sanitize(Settings settings);

// Environment overrides for headless runs (null = not set):
//   LAMBO_STEERING_DIRECT=1/0
//   LAMBO_STEERING_DEADZONE=<native deadzone>
//   LAMBO_STEERING_SENSITIVITY=<gain>
//   LAMBO_STEERING_EXPONENT=<exponent>
// Malformed values are ignored. The result is sanitized.
Settings with_overrides(Settings settings, const char* direct, const char* deadzone,
                        const char* sensitivity, const char* exponent);

// Pure input shaping in physical stick units. Deadzone trimming is normalized
// over the remaining throw, then exponent and gain are applied and the result
// is mapped back onto the stick scale. Sign is preserved; centred input stays 0.
std::int32_t shape_raw(std::int32_t raw, const Settings& settings);

// Packed game-thread settings query: bits 0-7 deadzone, bit 8 direct mode and
// bit 9 host shaping active. In direct mode the exponent is not active.
std::uint32_t guest_settings_bits(const Settings& settings);

// Packed shaping query: bits 8-15 contain the signed raw stick and bit 16 marks
// direct mode (which bypasses the exponent but keeps sensitivity gain).
std::int32_t shape_guest_query(std::uint32_t packed, const Settings& settings);

// Diagnostic curve index for this raw stick and deadzone: -1 for a centred
// stick or inside the deadzone (no curve entry), else 0..61.
int curve_index(std::int32_t raw, int native_deadzone);

// Frontend (main thread) publication; the game thread reads current().
void publish(const Settings& settings);
// Published settings with the process environment overrides applied.
Settings current();

} // namespace lambo::steering

// Read-only diagnostic after the guest has applied steering. The authored
// demand and sampled settings are passed explicitly to preserve trace meaning.
extern "C" void lambo_steering_observe(std::uint8_t* rdram, std::int32_t authored,
                                      std::uint32_t settings);

#endif
