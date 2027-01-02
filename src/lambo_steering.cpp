#include "lambo_steering.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "recomp.h"
#include "lambo_vehicle.h"

// Read-only diagnostic layout (USA ROM; see docs/vehicle-source.md):
// - 0x800CE6AA s16  current controller channel (1 = player one)
// - 0x800A39DC u32  selected pad pointer; player one is 0x800A39E0
// - 0x800A39E2 s8   port-zero pad stick X, +-80 at full deflection
// - 0x800A3A0E+ch*2 u16 per-channel scheme; 2 takes a separate -7/half path
//                       (0x8001B594) without the curve or accumulator
// - 0x80098694 s16  steering work value carried through the chain
// - 0x800CE79C s16  race difficulty: nonzero selects curve A, zero curve B
// - 0x80089174 / 0x800891F0  s16[62] response curves A (Expert) / B (Novice)
// - vehicle+0xB4 s16 slew accumulator; vehicle+0xB2 s16 steering demand
// All are game-thread state; only the observer reads them after guest updates.

namespace {

constexpr gpr guest(std::uint32_t address) {
    return static_cast<gpr>(static_cast<std::int32_t>(address));
}

constexpr std::uint32_t kCurrentChannelAddr = 0x800CE6AAu;
constexpr std::uint32_t kSelectedPadPtrAddr = 0x800A39DCu;
constexpr std::uint32_t kPortZeroPadAddr = 0x800A39E0u;
constexpr std::uint32_t kSchemeBaseAddr = 0x800A3A0Eu;
constexpr std::uint32_t kWorkValueAddr = 0x80098694u;
constexpr std::uint32_t kCurveAAddr = 0x80089174u;
constexpr std::uint32_t kCurveBAddr = 0x800891F0u;
constexpr std::uint32_t kAccumulatorOffset = offsetof(LamboVehicleRecord, steering_accumulator);
constexpr std::uint32_t kSpeedOffset = offsetof(LamboVehicleRecord, speed);
constexpr std::uint16_t kSchemeWithoutCurve = 2;

std::mutex g_settings_mutex;
lambo::steering::Settings g_published;

// Game-thread smoothing state. The updater advances it once through the bit-17
// query; the later direct-mode read reuses it. No wall clock is involved.
std::atomic<std::int32_t> g_smoothed_input{0};

// The updater is reading player one's pad (channel 1, port-zero pad record).
bool player_one_pad(std::uint8_t* rdram) {
    return static_cast<std::int16_t>(MEM_H(0, guest(kCurrentChannelAddr))) == 1 &&
        static_cast<std::uint32_t>(MEM_W(0, guest(kSelectedPadPtrAddr))) == kPortZeroPadAddr;
}

// Player one's human update with the curve path active, or false to stay stock.
bool player_one_update(std::uint8_t* rdram, int& vehicle) {
    if (!player_one_pad(rdram)) return false;
    const std::uint32_t scheme_addr = kSchemeBaseAddr + 2u; // channel 1
    if (static_cast<std::uint16_t>(MEM_HU(0, guest(scheme_addr))) == kSchemeWithoutCurve)
        return false;
    vehicle = static_cast<std::int16_t>(MEM_H(0, guest(LAMBO_GUEST_CURRENT_VEHICLE_ADDR)));
    return vehicle >= 0; // -1 is the ROM's inactive-vehicle sentinel
}

std::uint32_t vehicle_field(int vehicle, std::uint32_t offset) {
    return LAMBO_VEHICLE_BASE + static_cast<std::uint32_t>(vehicle) *
        static_cast<std::uint32_t>(sizeof(LamboVehicleRecord)) + offset;
}

// Optional per-update CSV trace (LAMBO_STEERING_TRACE=<path>). Game thread only.
struct Trace {
    std::FILE* file{};
    bool checked{};
    unsigned long update{};
};
Trace g_trace;

void close_trace() {
    if (g_trace.file == nullptr) return;
    std::fflush(g_trace.file);
    std::fclose(g_trace.file);
    g_trace.file = nullptr;
}

std::FILE* trace_file() {
    if (!g_trace.checked) {
        g_trace.checked = true;
        const char* path = std::getenv("LAMBO_STEERING_TRACE");
        if (path != nullptr && path[0] != '\0') {
            g_trace.file = std::fopen(path, "w");
            if (g_trace.file == nullptr) {
                std::fprintf(stderr, "[steering] cannot open trace %s: %s\n", path,
                             std::strerror(errno));
            } else {
                std::fputs("update,raw,shaped,selector,index,curve,authored,demand,accumulator,speed,direct\n",
                           g_trace.file);
                std::atexit(close_trace);
            }
        }
    }
    return g_trace.file;
}

} // namespace

namespace lambo::steering {

Settings sanitize(Settings s) {
    s.native_deadzone = std::clamp(s.native_deadzone, 0, kMaxDeadzone);
    s.sensitivity = std::clamp(s.sensitivity, kMinSensitivity, kDefaultSensitivity);
    s.response_exponent = std::clamp(s.response_exponent, kMinExponent, kMaxExponent);
    s.smoothing_attack = std::clamp(s.smoothing_attack, kMinSmoothingRate, kMaxSmoothingRate);
    s.smoothing_release = std::clamp(s.smoothing_release, kMinSmoothingRate, kMaxSmoothingRate);
    return s;
}

namespace {

double parse_double_override(const char* text, double fallback) {
    if (text == nullptr) return fallback;
    char* end = nullptr;
    const double value = std::strtod(text, &end);
    return end != text && *end == '\0' && std::isfinite(value) ? value : fallback;
}

int parse_int_override(const char* text, int fallback, int minimum, int maximum) {
    if (text == nullptr) return fallback;
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (end == text || *end != '\0') return fallback;
    return static_cast<int>(std::clamp(value, long(minimum), long(maximum)));
}

} // namespace

Settings with_overrides(Settings s, const char* direct, const char* deadzone,
                        const char* sensitivity, const char* exponent,
                        const char* smoothing, const char* attack, const char* release) {
    if (direct != nullptr) {
        if (std::strcmp(direct, "1") == 0) s.direct = true;
        else if (std::strcmp(direct, "0") == 0) s.direct = false;
    }
    if (deadzone != nullptr)
        s.native_deadzone = parse_int_override(deadzone, s.native_deadzone, 0, kMaxDeadzone);
    s.sensitivity = parse_double_override(sensitivity, s.sensitivity);
    s.response_exponent = parse_double_override(exponent, s.response_exponent);
    if (smoothing != nullptr) {
        if (std::strcmp(smoothing, "1") == 0) s.smoothing = true;
        else if (std::strcmp(smoothing, "0") == 0) s.smoothing = false;
    }
    s.smoothing_attack = parse_int_override(attack, s.smoothing_attack,
                                            kMinSmoothingRate, kMaxSmoothingRate);
    s.smoothing_release = parse_int_override(release, s.smoothing_release,
                                             kMinSmoothingRate, kMaxSmoothingRate);
    return sanitize(s);
}

std::int32_t shape_raw(std::int32_t raw, const Settings& settings_value) {
    const Settings settings = sanitize(settings_value);
    if (raw == 0) return 0;
    const std::int32_t sign = raw < 0 ? -1 : 1;
    const std::int32_t magnitude = std::min<std::int32_t>(std::abs(raw), kStickMax);
    const std::int32_t trimmed = magnitude - settings.native_deadzone;
    if (trimmed < 0) return sign * magnitude;
    const double span = static_cast<double>(kStickMax - settings.native_deadzone);
    const double normalized = std::min<double>(trimmed, span) / span;
    const double shaped = std::pow(normalized, settings.response_exponent) * settings.sensitivity;
    const auto output_trimmed = static_cast<std::int32_t>(std::floor(shaped * span + 0.5));
    return sign * std::min<std::int32_t>(settings.native_deadzone + output_trimmed, kStickMax);
}

std::uint32_t guest_settings_bits(const Settings& settings_value) {
    const Settings settings = sanitize(settings_value);
    const bool shaped = settings.sensitivity != kDefaultSensitivity ||
        (!settings.direct && settings.response_exponent != kDefaultExponent) || settings.smoothing;
    return static_cast<std::uint32_t>(settings.native_deadzone) |
        (settings.direct ? 256u : 0u) | (shaped ? 512u : 0u);
}

std::int32_t shape_guest_query(std::uint32_t packed, const Settings& settings_value) {
    Settings settings = sanitize(settings_value);
    if ((packed & 0x10000u) != 0) settings.response_exponent = kDefaultExponent;
    const auto raw = static_cast<std::int8_t>((packed >> 8) & 0xffu);
    return shape_raw(raw, settings);
}

namespace {

int sign_of(std::int32_t value) {
    return value < 0 ? -1 : 1;
}

// The part of a change per update that belongs to one of its ticks; see tick_share() of
// guest/native_ticks.h. Bits 18 and 19 of a query are log2 of the ticks, 20 and 21 the tick.
std::int32_t share_of(std::int32_t change, std::uint32_t packed) {
    const int shift = packed >> 18 & 3, tick = packed >> 20 & 3;
    return (change * (tick + 1) >> shift) - (change * tick >> shift);
}

std::int32_t advance_smoothing(std::int32_t output, std::int32_t target,
                               const Settings& settings, std::uint32_t packed) {
    if (output == target) return output;
    const bool opposite = output != 0 && target != 0 && sign_of(output) != sign_of(target);
    if (opposite) {
        // A reversal first pays the release cost back to center. It does not
        // spend part of the same update winding into the opposite corner.
        const std::int32_t magnitude = std::abs(output);
        const std::int32_t step = std::min(magnitude, share_of(settings.smoothing_release, packed));
        return output - sign_of(output) * step;
    }
    const bool releasing = target == 0 ||
        (output != 0 && sign_of(output) == sign_of(target) && std::abs(target) < std::abs(output));
    const std::int32_t rate = share_of(releasing ? settings.smoothing_release : settings.smoothing_attack, packed);
    const std::int32_t delta = target - output;
    return output + std::clamp(delta, -rate, rate);
}

} // namespace

std::int32_t transform_guest_query(std::uint32_t packed, const Settings& settings_value) {
    const Settings settings = sanitize(settings_value);
    const std::int32_t target = shape_guest_query(packed, settings);
    if (!settings.smoothing) {
        g_smoothed_input.store(0, std::memory_order_relaxed);
        return target;
    }
    if ((packed & 0x20000u) != 0) {
        const std::int32_t advanced = advance_smoothing(
            g_smoothed_input.load(std::memory_order_relaxed), target, settings, packed);
        g_smoothed_input.store(advanced, std::memory_order_relaxed);
    }
    return g_smoothed_input.load(std::memory_order_relaxed);
}

std::int32_t last_transformed_input() {
    return g_smoothed_input.load(std::memory_order_relaxed);
}

void reset_smoothing_state() {
    g_smoothed_input.store(0, std::memory_order_relaxed);
}

// Diagnostic curve lookup mirrors the guest index; it does not reshape input.
int curve_index(std::int32_t raw, int native_deadzone) {
    const std::int32_t trimmed = std::abs(raw) - native_deadzone;
    return raw == 0 || trimmed < 0 ? -1 : std::min<std::int32_t>(trimmed, kCurveMaxIndex);
}

void publish(const Settings& settings) {
    const Settings sanitized = sanitize(settings);
    {
        std::lock_guard lock(g_settings_mutex);
        g_published = sanitized;
    }
    if (!sanitized.smoothing) reset_smoothing_state();
}

Settings current() {
    Settings published;
    {
        std::lock_guard lock(g_settings_mutex);
        published = g_published;
    }
    static const char* const direct = std::getenv("LAMBO_STEERING_DIRECT");
    static const char* const deadzone = std::getenv("LAMBO_STEERING_DEADZONE");
    static const char* const sensitivity = std::getenv("LAMBO_STEERING_SENSITIVITY");
    static const char* const exponent = std::getenv("LAMBO_STEERING_EXPONENT");
    static const char* const smoothing = std::getenv("LAMBO_STEERING_SMOOTHING");
    static const char* const attack = std::getenv("LAMBO_STEERING_ATTACK");
    static const char* const release = std::getenv("LAMBO_STEERING_RELEASE");
    return with_overrides(published, direct, deadzone, sensitivity, exponent,
                          smoothing, attack, release);
}

} // namespace lambo::steering

extern "C" void lambo_steering_observe(std::uint8_t* rdram, std::int32_t authored,
                                      std::uint32_t snapshot) {
    using namespace lambo::steering;
    std::FILE* trace = trace_file();
    if (trace == nullptr) return;
    int vehicle = -1;
    if (!player_one_update(rdram, vehicle)) return;
    const int raw = static_cast<std::int8_t>(MEM_B(2, guest(kPortZeroPadAddr)));
    const std::uint32_t shape_query = (std::uint32_t(std::uint8_t(raw)) << 8) |
        ((snapshot & 256u) != 0 ? 0x10000u : 0u);
    const Settings current_settings = current();
    const int shaped = (snapshot & 512u) != 0 ?
        (current_settings.smoothing ? static_cast<int>(last_transformed_input()) :
         static_cast<int>(shape_guest_query(shape_query, current_settings))) : raw;
    const int selector = static_cast<std::int16_t>(MEM_H(0, guest(LAMBO_GUEST_RACE_DIFFICULTY_ADDR)));
    const int index = curve_index(shaped, static_cast<int>(snapshot & 255u));
    const std::uint32_t table = selector != 0 ? kCurveAAddr : kCurveBAddr;
    const int curve = index < 0 ? 0 : static_cast<std::int16_t>(MEM_H(0, guest(table + index * 2u)));
    const int demand = static_cast<std::int16_t>(MEM_H(0, guest(kWorkValueAddr)));
    const int accumulator = static_cast<std::int16_t>(MEM_H(0, guest(vehicle_field(vehicle, kAccumulatorOffset))));
    const long speed = static_cast<std::int32_t>(MEM_W(0, guest(vehicle_field(vehicle, kSpeedOffset))));
    std::fprintf(trace, "%lu,%d,%d,%d,%d,%d,%d,%d,%d,%ld,%d\n", ++g_trace.update,
                 raw, shaped, selector, index, curve, static_cast<int>(authored), demand,
                 accumulator, speed, (snapshot & 256u) ? 1 : 0);
}
