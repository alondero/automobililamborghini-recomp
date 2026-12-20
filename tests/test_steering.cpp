#include <cstdint>
#include <cstdlib>
#include <iostream>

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
           stock.sensitivity == kDefaultSensitivity && stock.response_exponent == kDefaultExponent,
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
    const Settings clamped = sanitize(wild);
    expect(clamped.sensitivity == kMinSensitivity && clamped.response_exponent == kMaxExponent,
           "shaping values clamp into their offered ranges");
}

void test_overrides() {
    using namespace lambo::steering;
    const Settings base{};
    const Settings set = with_overrides(base, "1", "0", "0.5", "2.5");
    expect(set.direct && set.native_deadzone == 0 && set.sensitivity == 0.5 &&
           set.response_exponent == 2.5, "direct, deadzone and shaping overrides apply");
    const Settings partial = with_overrides(base, nullptr, "8", nullptr, nullptr);
    expect(!partial.direct && partial.native_deadzone == 8, "a partial override keeps the rest");
    Settings on = base;
    on.direct = true;
    expect(!with_overrides(on, "0", nullptr, nullptr, nullptr).direct, "0 forces direct off");
    expect(with_overrides(base, nullptr, "50", "0.01", "99").native_deadzone == kMaxDeadzone,
           "an out-of-range deadzone override is clamped");
    const Settings clamped = with_overrides(base, nullptr, nullptr, "0.01", "99");
    expect(clamped.sensitivity == kMinSensitivity && clamped.response_exponent == kMaxExponent,
           "out-of-range shaping overrides are clamped");
    const Settings junk = with_overrides(base, "yes", "4x", "fast", "curve");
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
                             "LAMBO_STEERING_TRACE"}) {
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
    test_publication();
    if (failures != 0) {
        std::cerr << failures << " steering test(s) failed\n";
        return 1;
    }
    std::cout << "steering tests passed\n";
    return 0;
}
