#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "lambo_steering.h"

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void test_settings() {
    using namespace lambo::steering;
    const Settings stock{};
    expect(!stock.direct && stock.native_deadzone == kAuthoredDeadzone &&
           stock.sensitivity == kDefaultSensitivity && stock.response_exponent == kDefaultExponent &&
           !stock.smoothing && stock.smoothing_attack == kDefaultSmoothingAttack &&
           stock.smoothing_release == kDefaultSmoothingRelease,
           "defaults are the authored response");
    expect(sanitize(stock) == stock, "defaults are inside every range");
    Settings wild{};
    wild.native_deadzone = 99;
    expect(sanitize(wild).native_deadzone == kMaxDeadzone, "native deadzone clamps high");
    wild.native_deadzone = -5;
    expect(sanitize(wild).native_deadzone == 0, "native deadzone clamps low");
    wild = Settings{};
    wild.sensitivity = 0.01;
    wild.response_exponent = 99.0;
    wild.smoothing_attack = 0;
    wild.smoothing_release = 99;
    const Settings clamped = sanitize(wild);
    expect(clamped.sensitivity == kMinSensitivity && clamped.response_exponent == kMaxExponent &&
           clamped.smoothing_attack == kMinSmoothingRate && clamped.smoothing_release == kMaxSmoothingRate,
           "shaping and smoothing values clamp into their offered ranges");
}

void test_overrides() {
    using namespace lambo::steering;
    const Settings base{};
    const Settings set = with_overrides(base, "1", "0", "0.5", "2.5", "1", "5", "20");
    expect(set.direct && set.native_deadzone == 0 && set.sensitivity == 0.5 &&
           set.response_exponent == 2.5 && set.smoothing &&
           set.smoothing_attack == 5 && set.smoothing_release == 20,
           "all steering overrides apply");
    const Settings partial = with_overrides(base, nullptr, "8", nullptr, nullptr);
    expect(!partial.direct && partial.native_deadzone == 8, "a partial override keeps the rest");
    Settings on = base;
    on.direct = true;
    expect(!with_overrides(on, "0", nullptr, nullptr, nullptr).direct, "0 forces direct off");
    expect(with_overrides(base, nullptr, "50", "0.01", "99").native_deadzone == kMaxDeadzone,
           "an out-of-range deadzone override is clamped");
    const Settings clamped = with_overrides(base, nullptr, nullptr, "0.01", "99",
                                            nullptr, "0", "99");
    expect(clamped.sensitivity == kMinSensitivity && clamped.response_exponent == kMaxExponent &&
           clamped.smoothing_attack == kMinSmoothingRate && clamped.smoothing_release == kMaxSmoothingRate,
           "out-of-range shaping and smoothing overrides are clamped");
    const Settings junk = with_overrides(base, "yes", "4x", "fast", "curve", "yes", "fast", "slow");
    expect(junk == base, "malformed overrides are ignored");
    expect(with_overrides(base, nullptr, nullptr, "nan", "inf") == base,
           "non-finite shaping overrides are ignored");
}

void test_diagnostic_index() {
    using namespace lambo::steering;
    expect(curve_index(0, 0) == -1,
           "diagnostics report no curve entry for centred input at deadzone 0");
    expect(curve_index(30, 4) == 26 && curve_index(-30, 0) == 30 && curve_index(4, 4) == 0 &&
           curve_index(80, 4) == 61, "curve index trims and caps like the ROM");
    expect(curve_index(3, 4) == -1 && curve_index(0, 4) == -1,
           "inside the deadzone there is no curve entry");
}

void test_shaping() {
    using namespace lambo::steering;
    for (int raw = -kStickMax; raw <= kStickMax; ++raw) {
        if (shape_raw(raw, Settings{}) != raw) {
            expect(false, "default shaping is not bit-identical across the stick range");
            break;
        }
    }
    Settings sensitivity{};
    sensitivity.sensitivity = 0.5;
    expect(shape_raw(80, sensitivity) == 42 && shape_raw(-80, sensitivity) == -42 &&
           shape_raw(40, sensitivity) == 22,
           "sensitivity gain maps full physical throw below full game deflection");
    expect(shape_raw(3, sensitivity) == 3 && shape_raw(0, sensitivity) == 0,
           "shaping leaves centred and inside-deadzone input untouched");
    Settings cubic{};
    cubic.response_exponent = 3.0;
    expect(shape_raw(20, cubic) == 5 && shape_raw(40, cubic) == 12 &&
           shape_raw(-40, cubic) == -12,
           "cubic response softens input near center and preserves sign");
    Settings sharpening{};
    sharpening.response_exponent = 0.5;
    expect(shape_raw(5, sharpening) == 13 && shape_raw(20, sharpening) == 39,
           "exponents below one sharpen center response");
    Settings combined{};
    combined.native_deadzone = 10;
    combined.sensitivity = 0.5;
    combined.response_exponent = 2.0;
    expect(shape_raw(80, combined) == 45 && shape_raw(20, combined) == 11,
           "deadzone, gain and exponent compose over the remaining throw");
    int previous = -kStickMax;
    bool monotonic = true;
    for (int raw = -kStickMax + 1; raw <= kStickMax; ++raw) {
        const int value = shape_raw(raw, cubic);
        if (value < previous) monotonic = false;
        previous = value;
    }
    expect(monotonic, "cubic shaping remains monotonic across the stick range");
}

void test_guest_query_abi() {
    using namespace lambo::steering;
    expect(guest_settings_bits(Settings{}) == 4u, "default guest steering bits are the authored deadzone");
    Settings direct{};
    direct.direct = true;
    expect(guest_settings_bits(direct) == 260u, "direct mode sets bit 8 only at defaults");
    Settings cubic{};
    cubic.response_exponent = 3.0;
    expect(guest_settings_bits(cubic) == 516u, "an active exponent sets the shaping bit outside direct mode");
    cubic.direct = true;
    expect(guest_settings_bits(cubic) == 260u, "direct mode makes an exponent-only setting inactive");
    Settings direct_gain{};
    direct_gain.direct = true;
    direct_gain.sensitivity = 0.5;
    direct_gain.response_exponent = 3.0;
    expect(guest_settings_bits(direct_gain) == 772u,
           "direct mode keeps sensitivity shaping active while ignoring the exponent");
    Settings smoothing{};
    smoothing.smoothing = true;
    expect(guest_settings_bits(smoothing) == 516u,
           "smoothing activates the host input transformation query even without shaping");
    const std::uint32_t raw40 = 40u << 8;
    const std::uint32_t direct40 = raw40 | 0x10000u;
    expect(shape_guest_query(raw40, cubic) == 12, "the packed non-direct query applies the exponent");
    expect(shape_guest_query(direct40, cubic) == 40, "the packed direct query bypasses the exponent");
    expect(shape_guest_query(direct40, direct_gain) == 22,
           "the packed direct query still applies sensitivity gain");
    const std::uint32_t negative = (std::uint32_t(0xd8u) << 8) | 0x10000u;
    expect(shape_guest_query(negative, direct_gain) == -22,
           "the packed query decodes the signed stick byte and preserves its sign");
}

std::uint32_t packed_input(int raw, bool direct = false, bool advance = true) {
    return (std::uint32_t(static_cast<std::uint8_t>(raw)) << 8) |
        (direct ? 0x10000u : 0u) | (advance ? 0x20000u : 0u);
}

void test_smoothing() {
    using namespace lambo::steering;
    Settings smooth{};
    smooth.smoothing = true;
    smooth.smoothing_attack = 8;
    smooth.smoothing_release = 16;

    reset_smoothing_state();
    const int step_response[] = {8, 16, 24, 32, 40, 48, 56, 64, 72, 80};
    bool step_matches = true;
    for (int expected : step_response) {
        if (transform_guest_query(packed_input(80), smooth) != expected) step_matches = false;
    }
    expect(step_matches && last_transformed_input() == 80,
           "attack rate produces a deterministic step response");

    const int release_response[] = {64, 48, 32, 16, 0};
    bool release_matches = true;
    for (int expected : release_response) {
        if (transform_guest_query(packed_input(0), smooth) != expected) release_matches = false;
    }
    expect(release_matches && last_transformed_input() == 0,
           "release rate returns to center at its own rate");

    reset_smoothing_state();
    for (int i = 0; i < 10; ++i) transform_guest_query(packed_input(80), smooth);
    const int reversal[] = {64, 48, 32, 16, 0, -8, -16};
    bool reversal_matches = true;
    for (int expected : reversal) {
        if (transform_guest_query(packed_input(-40), smooth) != expected) reversal_matches = false;
    }
    expect(reversal_matches,
           "direction reversal releases through center before attacking the other way");

    reset_smoothing_state();
    const std::uint32_t advance = packed_input(80, true, true);
    const std::uint32_t repeat = packed_input(80, true, false);
    expect(transform_guest_query(advance, smooth) == 8 &&
           transform_guest_query(repeat, smooth) == 8 &&
           transform_guest_query(advance, smooth) == 16,
           "a same-frame direct-mode read does not consume another smoothing step");

    // The ticks of one update share its step: two at 60 Hz, four at 120 Hz.
    for (std::uint32_t shift = 1; shift <= 2; ++shift) {
        reset_smoothing_state();
        smooth.smoothing_attack = 7;
        bool whole = true, sooner = true;
        for (int update = 1; update <= 10; ++update) {
            const int before = last_transformed_input();
            for (std::uint32_t tick = 0; tick < 1u << shift; ++tick)
                transform_guest_query(packed_input(80) | shift << 18 | tick << 20, smooth);
            whole = whole && last_transformed_input() == 7 * update;
            sooner = sooner && last_transformed_input() > before;
        }
        expect(whole && sooner, "the ticks of an update add up to its smoothing step");
    }

    reset_smoothing_state();
    smooth.smoothing_attack = 80;
    smooth.smoothing_release = 80;
    expect(transform_guest_query(packed_input(80), smooth) == 80 &&
           transform_guest_query(packed_input(0), smooth) == 0 &&
           transform_guest_query(packed_input(80), smooth) == 80 &&
           transform_guest_query(packed_input(-80), smooth) == 0 &&
           transform_guest_query(packed_input(-80), smooth) == -80,
           "maximum smoothing rates preserve fast flick steering");

    const int inputs[] = {80, 80, 0, 0, -40, -40, 0};
    std::vector<int> first;
    std::vector<int> second;
    reset_smoothing_state();
    for (int raw : inputs) first.push_back(transform_guest_query(packed_input(raw), smooth));
    reset_smoothing_state();
    for (int raw : inputs) second.push_back(transform_guest_query(packed_input(raw), smooth));
    expect(first == second, "identical input sequences produce identical smoothed output");

    const Settings off{};
    reset_smoothing_state();
    expect(transform_guest_query(packed_input(80), off) == 80 &&
           transform_guest_query(packed_input(-40), off) == -40,
           "off mode is immediate passthrough");

    reset_smoothing_state();
    smooth.smoothing_attack = 8;
    transform_guest_query(packed_input(80), smooth);
    publish(Settings{});
    expect(last_transformed_input() == 0,
           "publishing settings with smoothing off resets the limiter");
    reset_smoothing_state();
}

void test_publication() {
    using namespace lambo::steering;
    publish(Settings{true, 9});
    expect(current() == Settings{true, 9}, "published settings reach game-thread snapshots");
    publish(Settings{false, 99});
    expect(current() == Settings{false, kMaxDeadzone}, "publication clamps an invalid deadzone");
    publish(Settings{});
    expect(current() == Settings{}, "defaults can be restored live");
}

} // namespace

int main() {
    for (const char* name : {"LAMBO_STEERING_DIRECT", "LAMBO_STEERING_DEADZONE",
                             "LAMBO_STEERING_SENSITIVITY", "LAMBO_STEERING_EXPONENT",
                             "LAMBO_STEERING_SMOOTHING", "LAMBO_STEERING_ATTACK",
                             "LAMBO_STEERING_RELEASE", "LAMBO_STEERING_TRACE"}) {
        if (std::getenv(name) != nullptr) {
            std::cerr << "unset " << name << " before running this test\n";
            return 2;
        }
    }
    test_settings();
    test_overrides();
    test_diagnostic_index();
    test_shaping();
    test_guest_query_abi();
    test_smoothing();
    test_publication();
    if (failures != 0) {
        std::cerr << failures << " steering test(s) failed\n";
        return 1;
    }
    std::cout << "steering tests passed\n";
    return 0;
}
