// The forces, the trigger effects and what reaches SDL. The production sources run
// against recording SDL fakes: no device, no SDL library.
#include "controls/lambo_ffb.h"
#include "controls/lambo_haptics.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {
int failures = 0;
void expect(bool good, const std::string& message) {
    if (!good) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}

struct Device {
    SDL_JoystickID id = 0;
    SDL_JoystickType type = SDL_JOYSTICK_TYPE_WHEEL;
    SDL_GameControllerType pad = SDL_CONTROLLER_TYPE_UNKNOWN;
    unsigned able = SDL_HAPTIC_CONSTANT | SDL_HAPTIC_SINE | SDL_HAPTIC_DAMPER | SDL_HAPTIC_AUTOCENTER | SDL_HAPTIC_GAIN;
    bool attached = true, refuses = false;
    int opens = 0, autocenter = -1;
    bool haptic_open = false;
    std::vector<SDL_HapticEffect> effects;
    std::vector<bool> running;
    int updates = 0;
    // As a controller.
    Uint16 vendor = 0, product = 0;
    bool trigger_motors = false, takes_effects = false;
    Uint16 left = 0, right = 0;
    int rumbles = 0, reports = 0;
    lambo::haptics::DualSensePacket report{};

    bool pulling() const {
        for (const bool on : running) if (on) return true;
        return false;
    }
    int level() const { return running.empty() || !running[0] ? 0 : effects[0].constant.level; }
};
std::vector<Device*> devices;
bool haptic_ready = false, haptic_broken = false;
Device* as_device(void* handle) { return static_cast<Device*>(handle); }
}

extern "C" {
Uint32 SDLCALL SDL_WasInit(Uint32 flags) { return haptic_ready ? flags : 0; }
int SDLCALL SDL_InitSubSystem(Uint32) { haptic_ready = !haptic_broken; return haptic_broken ? -1 : 0; }
const char* SDLCALL SDL_GetError(void) { return "fake"; }
int SDLCALL SDL_NumJoysticks(void) { return int(devices.size()); }
SDL_JoystickType SDLCALL SDL_JoystickGetDeviceType(int i) { return devices[size_t(i)]->type; }
SDL_GameControllerType SDLCALL SDL_GameControllerTypeForIndex(int i) { return devices[size_t(i)]->pad; }
SDL_JoystickID SDLCALL SDL_JoystickGetDeviceInstanceID(int i) { return devices[size_t(i)]->id; }
SDL_Joystick* SDLCALL SDL_JoystickOpen(int i) { ++devices[size_t(i)]->opens; return reinterpret_cast<SDL_Joystick*>(devices[size_t(i)]); }
void SDLCALL SDL_JoystickClose(SDL_Joystick* joystick) { --as_device(joystick)->opens; }
SDL_bool SDLCALL SDL_JoystickGetAttached(SDL_Joystick* joystick) { return as_device(joystick)->attached ? SDL_TRUE : SDL_FALSE; }
SDL_JoystickID SDLCALL SDL_JoystickInstanceID(SDL_Joystick* joystick) { return as_device(joystick)->id; }
const char* SDLCALL SDL_JoystickName(SDL_Joystick*) { return "fake wheel"; }
int SDLCALL SDL_JoystickIsHaptic(SDL_Joystick* joystick) { return as_device(joystick)->able != 0; }
SDL_Haptic* SDLCALL SDL_HapticOpenFromJoystick(SDL_Joystick* joystick) {
    as_device(joystick)->haptic_open = true;
    return reinterpret_cast<SDL_Haptic*>(joystick);
}
void SDLCALL SDL_HapticClose(SDL_Haptic* haptic) {
    Device& device = *as_device(haptic);
    device.haptic_open = false;
    device.effects.clear();
    device.running.clear();
}
unsigned int SDLCALL SDL_HapticQuery(SDL_Haptic* haptic) { return as_device(haptic)->able; }
int SDLCALL SDL_HapticSetAutocenter(SDL_Haptic* haptic, int value) { as_device(haptic)->autocenter = value; return 0; }
int SDLCALL SDL_HapticSetGain(SDL_Haptic*, int) { return 0; }
int SDLCALL SDL_HapticNewEffect(SDL_Haptic* haptic, SDL_HapticEffect* effect) {
    Device& device = *as_device(haptic);
    device.effects.push_back(*effect);
    device.running.push_back(false);
    return int(device.effects.size()) - 1;
}
int SDLCALL SDL_HapticUpdateEffect(SDL_Haptic* haptic, int effect, SDL_HapticEffect* data) {
    Device& device = *as_device(haptic);
    if (device.refuses) return -1;
    expect(device.effects[size_t(effect)].type == data->type, "an effect changed its type");
    expect(data->constant.length != SDL_HAPTIC_INFINITY && data->constant.length <= 1000, "a force must end by itself");
    device.effects[size_t(effect)] = *data;
    ++device.updates;
    return 0;
}
int SDLCALL SDL_HapticRunEffect(SDL_Haptic* haptic, int effect, Uint32) { as_device(haptic)->running[size_t(effect)] = true; return 0; }
int SDLCALL SDL_HapticStopEffect(SDL_Haptic* haptic, int effect) { as_device(haptic)->running[size_t(effect)] = false; return 0; }
SDL_Joystick* SDLCALL SDL_GameControllerGetJoystick(SDL_GameController* pad) { return reinterpret_cast<SDL_Joystick*>(pad); }
SDL_GameController* SDLCALL SDL_GameControllerFromInstanceID(SDL_JoystickID id) {
    for (Device* device : devices) if (device->id == id) return reinterpret_cast<SDL_GameController*>(device);
    return nullptr;
}
SDL_bool SDLCALL SDL_GameControllerGetAttached(SDL_GameController* pad) { return as_device(pad)->attached ? SDL_TRUE : SDL_FALSE; }
Uint16 SDLCALL SDL_GameControllerGetVendor(SDL_GameController* pad) { return as_device(pad)->vendor; }
Uint16 SDLCALL SDL_GameControllerGetProduct(SDL_GameController* pad) { return as_device(pad)->product; }
int SDLCALL SDL_GameControllerRumbleTriggers(SDL_GameController* pad, Uint16 left, Uint16 right, Uint32 length) {
    Device& device = *as_device(pad);
    ++device.rumbles;
    expect(length > 0 && length <= 1000, "trigger rumble must end by itself");
    if (!device.trigger_motors) return -1;
    device.left = left;
    device.right = right;
    return 0;
}
int SDLCALL SDL_GameControllerSendEffect(SDL_GameController* pad, const void* data, int size) {
    Device& device = *as_device(pad);
    ++device.reports;
    expect(size == int(device.report.size()), "report size");
    if (!device.takes_effects) return -1;
    std::copy_n(static_cast<const std::uint8_t*>(data), size, device.report.begin());
    return 0;
}
}

namespace {
constexpr float kFrame = 1.0f / 60;

LamboVehicleTelemetry driving(int steering = 0) {
    LamboVehicleTelemetry car{};
    car.update = 1;
    car.speed = 150;
    car.forward_speed = 80;
    car.steering = steering;
    car.gear = 3;
    for (auto& wheel : car.wheel) { wheel.grounded = 1; wheel.load = 1; wheel.roll_rate = 80 * 14.694f; }
    return car;
}
lambo::ffb::Settings wheel_on() {
    lambo::ffb::Settings settings;
    settings.enabled = true;
    settings.strength = 1;
    settings.damping = 0;
    return settings;
}
// The force once the smoothing has settled.
lambo::ffb::Force settled(const LamboVehicleTelemetry& car, const lambo::ffb::Settings& settings = wheel_on()) {
    lambo::ffb::Feel feel;
    lambo::ffb::Force force;
    for (int i = 0; i < 60; ++i) force = feel.step(&car, settings, kFrame);
    return force;
}

void test_forces() {
    lambo::ffb::Feel feel;
    const auto car = driving(10);
    for (int i = 0; i < 30; ++i) feel.step(&car, wheel_on(), kFrame);
    expect(!feel.step(nullptr, wheel_on(), kFrame).any(), "no force in menus or a pause, at once");
    expect(!settled(car, {}).any(), "no force while the option is off");
    auto parked = driving(20);
    parked.speed = 0;
    parked.forward_speed = 0;
    expect(settled(parked).torque == 0 && settled(parked).vibration == 0, "no force at rest");

    expect(settled(driving(0)).torque == 0, "straight ahead has no pull");
    expect(settled(driving(10)).torque < -0.3f && settled(driving(-10)).torque > 0.3f, "the pull opposes the steering");
    expect(std::abs(settled(driving(3)).torque) < std::abs(settled(driving(10)).torque), "the pull grows with the angle");
    auto slide = driving(0);
    slide.side_speed = 20;
    expect(settled(slide).torque < -0.3f, "a slide steers the wheels toward the way the car travels");
    slide.steering = -int(std::lround(std::atan2(20.0, 80.0) * 57.29578));
    expect(std::abs(settled(slide).torque) < 0.1f, "steered into the slide, the pull is gone");

    float before = std::abs(settled(driving(10)).torque);
    const float whole = before;
    for (int i = 1; i <= 100; ++i) {
        auto car = driving(10);
        car.wheel[0].slip = car.wheel[1].slip = float(i) / 100;
        const float now = std::abs(settled(car).torque);
        expect(now <= before + 1e-4f && before - now < 0.03f, "the pull falls smoothly as the front slides");
        before = now;
    }
    expect(before < whole * 0.4f && before > 0, "a front without grip is light");
    auto light = driving(10);
    light.wheel[0].load = light.wheel[1].load = 0.3f;
    expect(std::abs(settled(light).torque) < whole * 0.5f, "less load, less pull");
    auto flying = driving(10);
    for (auto& wheel : flying.wheel) wheel.grounded = 0;
    expect(settled(flying).torque == 0, "no pull in the air");
    auto reversing = driving(10);
    reversing.forward_speed = -20;
    expect(settled(reversing).torque == 0, "no pull in reverse, where it would not centre");

    expect(settled(driving()).vibration == 0, "asphalt does not shake");
    auto kerb = driving();
    kerb.wheel[1].surface = 3;
    auto grass = kerb;
    for (auto& wheel : grass.wheel) wheel.surface = 3;
    expect(settled(kerb).vibration > 0 && settled(grass).vibration > settled(kerb).vibration, "kerbs and rough ground shake");
    expect(settled(kerb).period_ms != settled(grass).period_ms, "kerbs and rough ground feel different");

    lambo::ffb::Feel hit;
    auto wall = driving();
    hit.step(&wall, wheel_on(), kFrame);
    wall.update = 2;
    wall.wall_corners = 1;
    wall.wall_impact = 60;
    expect(hit.step(&wall, wheel_on(), kFrame).vibration > 0.9f, "a hard wall is a full jolt at once");
    float jolt = 1;
    for (int i = 0; i < 60; ++i) jolt = hit.step(&wall, wheel_on(), kFrame).vibration;
    expect(jolt == 0, "one hit is one jolt, although the sample stays");

    auto settings = wheel_on();
    settings.strength = 0.5f;
    expect(std::abs(settled(driving(10), settings).torque + whole / 2) < 0.01f, "strength scales the pull");
    settings.damping = 0.4f;
    expect(settled(driving(10), settings).damping == 0.4f, "damping is passed on");
    settings = wheel_on();
    settings.deadzone = 0.3f;
    expect(settled(driving(1), settings).torque == 0 && settled(driving(10), settings).torque < 0, "deadzone drops weak forces only");
}

void test_limits() {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    for (const float wild : {0.0f, 1e30f, -1e30f, inf, -inf, nan}) {
        for (const int whole : {0, 30000, -30000}) {
            LamboVehicleTelemetry car = driving(whole);
            car.speed = whole;
            car.wall_corners = 4;
            car.forward_speed = car.side_speed = car.yaw_rate = car.wall_impact = car.brake = wild;
            for (auto& wheel : car.wheel) wheel.load = wheel.slip = wheel.spin = wheel.roll_rate = wild;
            lambo::ffb::Settings settings = wheel_on();
            settings.strength = settings.damping = settings.deadzone = wild;
            for (const auto& used : {settings, wheel_on()}) {
                lambo::ffb::Feel feel;
                for (int i = 0; i < 5; ++i) {
                    const auto force = feel.step(&car, used, i == 2 ? wild : kFrame);
                    expect(force.torque >= -1 && force.torque <= 1 && force.vibration >= 0 && force.vibration <= 1 &&
                           force.damping >= 0 && force.damping <= 1, "a force left its limits");
                }
            }
            lambo::haptics::Feel feel;
            for (int i = 0; i < 5; ++i) {
                const auto triggers = feel.step(&car, i == 2 ? wild : kFrame);
                expect(triggers.left >= 0 && triggers.left <= 1 && triggers.right >= 0 && triggers.right <= 1 &&
                       triggers.brake >= 0 && triggers.brake <= 1, "a trigger left its limits");
                lambo::haptics::dualsense_packet(triggers, wild);
            }
        }
    }
}

void test_wheel() {
    using lambo::ffb::Force;
    const Force pull{0.5f, 0.25f, 40, 0.1f};
    Device pad;
    pad.id = 1;
    pad.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    pad.pad = SDL_CONTROLLER_TYPE_XBOXONE;
    Device rumbler; // no name in SDL, and only rumble motors
    rumbler.id = 2;
    rumbler.type = SDL_JOYSTICK_TYPE_UNKNOWN;
    rumbler.able = SDL_HAPTIC_LEFTRIGHT;
    Device device;
    device.id = 3;
    devices = {&pad, &rumbler};

    lambo::ffb::Wheel wheel;
    wheel.apply({}, false, 0);
    expect(!haptic_ready, "nothing is opened before a force is wanted");
    wheel.apply(pull, false, 0);
    expect(!wheel.open() && pad.opens == 0 && rumbler.opens == 0, "a gamepad is not a wheel");

    devices.push_back(&device);
    wheel.apply(pull, false, 0);
    expect(wheel.open() && device.autocenter == 0, "a wheel that is plugged in later is used");
    expect(device.level() == -16384, "a turn to the right is a force from the left");
    expect(device.effects[1].periodic.magnitude == 8192 && device.effects[1].periodic.period == 40, "vibration");
    expect(device.effects[2].condition.right_coeff[0] == 3277 && device.effects[2].condition.right_sat[0] == 0xFFFF, "damper");
    const int sent = device.updates;
    wheel.apply(pull, false, 10);
    expect(device.updates == sent, "an equal force is not sent again");
    wheel.apply(pull, false, lambo::ffb::Wheel::kRenewMs);
    expect(device.updates > sent, "a held force is renewed before it ends");
    static_assert(lambo::ffb::Wheel::kRenewMs < lambo::ffb::Wheel::kForceMs);
    wheel.apply(pull, true, 300);
    expect(device.level() == 16384, "reverse turns the force around");
    wheel.apply({}, true, 310);
    expect(!device.pulling() && wheel.open(), "no force wanted: the wheel is let go");

    wheel.apply(pull, false, 320);
    device.attached = false;
    devices.pop_back();
    wheel.apply(pull, false, 330);
    expect(!wheel.open() && !device.pulling() && !device.haptic_open && device.opens == 0, "a disconnected wheel is released");
    device.attached = true;
    device.id = 4;
    devices.push_back(&device);
    wheel.apply(pull, false, 340);
    expect(wheel.open() && device.pulling(), "it works again when it returns");
    wheel.close();
    expect(!device.pulling() && !device.haptic_open && device.opens == 0, "shutdown leaves no force");

    device.refuses = true;
    wheel.apply(pull, false, 350);
    wheel.apply(pull, false, 360);
    expect(!wheel.open() && device.opens == 0, "a wheel that fails is let go");
    device.refuses = false;
    wheel.apply(pull, false, 370);
    expect(!wheel.open(), "and not tried every frame");
    wheel.close();
    wheel.apply(pull, false, 380);
    expect(wheel.open(), "until the option is turned off and on");
    wheel.close();

    device.able = SDL_HAPTIC_CONSTANT;
    device.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER; // unnamed, with a player's own mapping
    wheel.apply(pull, false, 390);
    expect(wheel.open() && device.level() == -16384 && device.effects.size() == 1, "a wheel with only a constant force works");
    wheel.close();

    haptic_ready = false;
    haptic_broken = true;
    wheel.apply(pull, false, 400);
    expect(!wheel.open(), "a system without haptics is quiet");
    haptic_broken = false;
    devices.clear();
}

void test_triggers() {
    lambo::haptics::Feel feel;
    auto car = driving();
    expect(feel.step(&car, kFrame).left == 0 && feel.step(&car, kFrame).right == 0, "steady driving is quiet");
    car.brake = 0.5f;
    expect(feel.step(&car, kFrame).left == 0, "gentle braking is quiet");
    car.brake = 1;
    auto fast = car;
    for (auto& wheel : fast.wheel) wheel.roll_rate = 2500;
    expect(feel.step(&fast, kFrame).left == 0, "full brake above the lock rate is quiet");
    int on = 0, off = 0;
    for (int i = 0; i < 60; ++i) {
        const auto triggers = feel.step(&car, kFrame);
        expect(triggers.right == 0, "a lockup is only in the brake");
        (triggers.left > 0 ? on : off) += 1;
    }
    expect(on > 15 && off > 15, "a lockup pulses");
    car.speed = 0;
    expect(feel.step(&car, kFrame).left == 0, "a car at rest does not lock");

    car = driving();
    car.wheel[0].spin = 10;
    expect(feel.step(&car, kFrame).right == 0, "front wheels are not driven");
    car.wheel[3].spin = 0.1f;
    const float little = feel.step(&car, kFrame).right;
    car.wheel[3].spin = 4;
    const auto much = feel.step(&car, kFrame);
    expect(little > 0 && much.right > little && much.left == 0, "wheelspin is in the accelerator");

    lambo::haptics::Feel gears;
    car = driving();
    expect(!gears.step(&car, kFrame).shift, "the first gear seen is not a shift");
    car.gear = 4;
    expect(gears.step(&car, kFrame).shift, "a shift clicks");
    for (int i = 0; i < 10; ++i) gears.step(&car, kFrame);
    expect(!gears.step(&car, kFrame).shift, "for a moment");
    expect(!gears.step(nullptr, kFrame).driving, "nobody drives");
}

void test_trigger_output() {
    using namespace lambo::haptics;
    // The layout of DS5EffectsState_t in SDL: right effect at 10, left at 21.
    const auto idle = dualsense_packet({}, 1);
    expect(idle[0] == 0x0C && idle[10] == 0x05 && idle[21] == 0x05, "idle triggers are free");
    Triggers triggers;
    triggers.driving = true;
    int stiff = 0;
    for (const float brake : {0.0f, 0.5f, 1.0f}) {
        triggers.brake = brake;
        const auto packet = dualsense_packet(triggers, 1);
        expect(packet[21] == 0x01 && packet[23] > stiff, "the brake gets stiffer");
        stiff = packet[23];
    }
    triggers.left = 1;
    triggers.shift = true;
    const auto busy = dualsense_packet(triggers, 1);
    expect(busy[21] == 0x06 && busy[23] == 63 && busy[10] == 0x06 && busy[12] == 63, "lockup and shift shake the triggers");
    for (std::size_t i = 1; i < busy.size(); ++i)
        expect((i >= 10 && i < 32) || busy[i] == 0, "rumble, sound and lights are not touched");
    expect(dualsense_packet(triggers, 0) == idle, "strength 0 is off");

    Device xbox, sony, plain;
    xbox.id = 11; xbox.vendor = 0x045E; xbox.product = 0x0B12; xbox.trigger_motors = true;
    sony.id = 12; sony.vendor = 0x054C; sony.product = 0x0CE6; sony.takes_effects = true;
    plain.id = 13; plain.vendor = 0x057E; plain.product = 0x2009;
    devices = {&xbox, &sony, &plain};
    std::vector<SDL_GameController*> pads;
    for (Device* device : devices) pads.push_back(reinterpret_cast<SDL_GameController*>(device));

    Output output;
    triggers = {1.0f, 0.5f, 1.0f, false, true};
    output.apply(pads, triggers, {true, true, 1.0f}, 0);
    output.apply(pads, triggers, {true, true, 1.0f}, 500);
    expect(xbox.left == 0xFFFF && xbox.right == 0x8000 && xbox.reports == 0, "impulse triggers");
    expect(sony.report[21] == 0x06 && sony.report[10] == 0x06 && sony.reports == 1, "adaptive triggers, sent once");
    expect(plain.rumbles == 1 && plain.reports == 0, "a controller without the feature is asked once");
    output.apply(pads, triggers, {true, true, 0.5f}, 510);
    expect(xbox.left == 0x8000, "rumble strength counts");
    output.apply(pads, triggers, {false, true, 1.0f}, 520);
    expect(xbox.left == 0 && xbox.right == 0, "trigger rumble off is silent");
    output.apply(pads, triggers, {true, false, 1.0f}, 530);
    expect(sony.report == idle && xbox.left == 0xFFFF, "adaptive triggers off are free");
    output.apply(pads, triggers, {true, true, 1.0f}, 540);
    output.apply(pads, {}, {true, true, 1.0f}, 550);
    expect(sony.report == idle && xbox.left == 0, "a pause frees the triggers");
    output.apply(pads, triggers, {true, true, 1.0f}, 560);
    sony.attached = false;
    const int reports = sony.reports;
    output.close();
    expect(xbox.left == 0 && xbox.right == 0, "shutdown frees the triggers");
    expect(sony.reports == reports, "a disconnected controller is left alone");
    expect(!is_dualsense(0x054C, 0x09CC) && !is_dualsense(0x045E, 0x0CE6) && is_dualsense(0x054C, 0x0DF2), "only a DualSense");
    devices.clear();
}
}

int main() {
    test_forces();
    test_limits();
    test_wheel();
    test_triggers();
    test_trigger_output();
    if (failures) return 1;
    std::cout << "force feedback and triggers passed\n";
}
