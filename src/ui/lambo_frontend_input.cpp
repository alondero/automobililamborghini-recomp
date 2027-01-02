#include "lambo_frontend_input.h"
#include "lambo_feedback.h"
#include "lambo_prompts.h"
#include "lambo_camera_control.h"
#include "lambo_showroom.h"
#include "lambo_config.h"
#include "lambo_driving_assists.h"
#include "lambo_input_gate.h"
#include "lambo_log.h"
#include "lambo_paths.h"
#include "lambo_replay_viewer.h"
#include "lambo_steering.h"
#include "recompinput/profiles.h"
#include "recompinput/input_binding.h"
#include "recompinput/input_events.h"
#include "recompinput/input_state.h"
#include "recompui/config.h"
#include "recompui/recompui.h"
#include "librecomp/game.hpp"
#include "json/json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <SDL.h>

namespace lambo::ui {
namespace {
std::mutex pedal_mutex;
lambo::controls::Profile pedal_profile = lambo::controls::default_profile();
lambo::driving::Settings driving_settings;
lambo::driving::TiltSteering tilt;
SDL_Sensor* phone_gyro = nullptr;
SDL_Sensor* phone_accel = nullptr;
bool sensors_initialized = false;
bool sensor_attempted = false;
Uint32 sensor_retry = 0, sensor_sample_time = 0;
Uint32 gyro_event_time = 0, accel_event_time = 0;
bool have_gyro_event = false, have_accel_event = false;
bool motion_valid = false;
bool app_foreground = true;
bool window_focused = true;
bool was_active = false;

void close_phone_sensors() {
    const bool had_sensor_state = phone_gyro || phone_accel || sensors_initialized;
    if (phone_gyro) SDL_SensorClose(phone_gyro);
    if (phone_accel) SDL_SensorClose(phone_accel);
    phone_gyro = phone_accel = nullptr;
    if (sensors_initialized) SDL_QuitSubSystem(SDL_INIT_SENSOR);
    sensors_initialized = false;
    sensor_attempted = false;
    sensor_sample_time = 0;
    have_gyro_event = have_accel_event = false;
    motion_valid = false;
    if (had_sensor_state) tilt.recenter();
}

void ensure_phone_sensors(Uint32 now) {
    if (phone_gyro && phone_accel) return;
    if (sensor_attempted && now - sensor_retry < 1000u) return;
    sensor_attempted = true;
    sensor_retry = now;

    if (!sensors_initialized) {
        sensors_initialized = SDL_InitSubSystem(SDL_INIT_SENSOR) == 0;
        if (!sensors_initialized) return;
    }

    for (int i = 0; i < SDL_NumSensors(); ++i) {
        const auto type = SDL_SensorGetDeviceType(i);
        if (!phone_gyro && type == SDL_SENSOR_GYRO) {
            phone_gyro = SDL_SensorOpen(i);
            if (phone_gyro) have_gyro_event = false;
        }
        if (!phone_accel && type == SDL_SENSOR_ACCEL) {
            phone_accel = SDL_SensorOpen(i);
            if (phone_accel) have_accel_event = false;
        }
    }
}

void read_driving_settings() {
    auto& page = recompui::config::get_config("driving-controls");
    driving_settings.gyro = std::get<bool>(page.get_option_value("gyro"));
    driving_settings.auto_accelerate = std::get<bool>(page.get_option_value("auto_accelerate"));
    driving_settings.invert = std::get<bool>(page.get_option_value("gyro_invert"));
    driving_settings.full_lock_degrees = float(std::get<double>(page.get_option_value("gyro_range")));
    driving_settings.deadzone_degrees = float(std::get<double>(page.get_option_value("gyro_deadzone")));
    // Settings and sensor sampling both run under frontend_mutex(). Applying
    // new controls explicitly starts a fresh neutral session.
    tilt.recenter();
    motion_valid = false;
    was_active = false;
}
void read_steering() {
    auto& page = recompui::config::get_config("driving-controls");
    lambo::steering::Settings steering;
    steering.direct = std::get<bool>(page.get_option_value("steering_direct"));
    steering.native_deadzone = int(std::lround(std::get<double>(page.get_option_value("steering_game_deadzone"))));
    steering.sensitivity = std::get<double>(page.get_option_value("steering_sensitivity"));
    steering.response_exponent = std::get<double>(page.get_option_value("steering_exponent"));
    steering.smoothing = std::get<bool>(page.get_option_value("steering_smoothing"));
    steering.smoothing_attack = int(std::lround(std::get<double>(page.get_option_value("steering_smoothing_attack"))));
    steering.smoothing_release = int(std::lround(std::get<double>(page.get_option_value("steering_smoothing_release"))));
    lambo::steering::publish(steering);
}
void read_camera() {
    auto& page = recompui::config::get_config("driving-controls");
    lambo::camera::Settings camera;
    camera.stick = std::get<bool>(page.get_option_value("camera_stick"));
    camera.view_button = std::get<bool>(page.get_option_value("camera_view_button"));
    camera.invert_x = std::get<bool>(page.get_option_value("camera_invert_x"));
    camera.invert_y = std::get<bool>(page.get_option_value("camera_invert_y"));
    camera.recentre = std::get<bool>(page.get_option_value("camera_return"));
    camera.sensitivity = float(std::get<double>(page.get_option_value("camera_sensitivity")));
    camera.deadzone = float(std::get<double>(page.get_option_value("camera_deadzone")));
    lambo::camera::publish_settings(camera);
}
using namespace recompinput;
using recomp::config::ConfigOptionEnumOption;
constexpr GameInput targets[] = {GameInput::A, GameInput::B, GameInput::Z, GameInput::START,
    GameInput::L, GameInput::R, GameInput::DPAD_UP, GameInput::DPAD_DOWN, GameInput::DPAD_LEFT,
    GameInput::DPAD_RIGHT, GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT};

struct KeyboardMenuDefault {
    GameInput input;
    SDL_Scancode key;
    const recompui::menu_action_mapping::key_map* action;
};

const KeyboardMenuDefault keyboard_menu_defaults[] = {
    {GameInput::TOGGLE_MENU, SDL_SCANCODE_ESCAPE, &recompui::menu_action_mapping::toggle},
    {GameInput::ACCEPT_MENU, SDL_SCANCODE_RETURN, &recompui::menu_action_mapping::accept},
    {GameInput::BACK_MENU, SDL_SCANCODE_F2, &recompui::menu_action_mapping::back},
    {GameInput::APPLY_MENU, SDL_SCANCODE_F, &recompui::menu_action_mapping::apply},
    {GameInput::TAB_LEFT_MENU, SDL_SCANCODE_F3, &recompui::menu_action_mapping::tab_left},
    {GameInput::TAB_RIGHT_MENU, SDL_SCANCODE_F4, &recompui::menu_action_mapping::tab_right},
};

bool keyboard_binding_matches(int profile, GameInput input, SDL_Scancode key) {
    for (size_t binding = 0; binding < num_bindings_per_input; ++binding) {
        const auto& field = profiles::get_input_binding(profile, input, binding);
        if (field.input_type == InputType::Keyboard && field.input_id == key) return true;
    }
    return false;
}

bool is_right_stick(const InputField& field) {
    const int axis = std::abs(field.input_id) - 1;
    return field.input_type == InputType::ControllerAnalog &&
           (axis == SDL_CONTROLLER_AXIS_RIGHTX || axis == SDL_CONTROLLER_AXIS_RIGHTY);
}

// Whether `match` accepts any binding of an N64 button or stick direction.
template <class Match> bool any_game_binding(int profile, Match match) {
    const auto matches = [&](GameInput input) {
        for (size_t binding = 0; binding < num_bindings_per_input; ++binding)
            if (match(input, profiles::get_input_binding(profile, input, binding))) return true;
        return false;
    };
    return std::any_of(std::begin(targets), std::end(targets), matches) ||
           matches(GameInput::X_AXIS_POS) || matches(GameInput::X_AXIS_NEG) ||
           matches(GameInput::Y_AXIS_POS) || matches(GameInput::Y_AXIS_NEG);
}

// The camera may take the right stick from the C buttons, its default use. A
// player who steers, accelerates, brakes or shifts up with it keeps it.
bool drives_with_right_stick(int player, int profile) {
    const auto drives = [](GameInput input, const InputField& field) {
        return input != GameInput::C_UP && input != GameInput::C_DOWN && input != GameInput::C_LEFT &&
               input != GameInput::C_RIGHT && is_right_stick(field);
    };
    if (any_game_binding(profile, drives)) return true;
    if (player != 0) return false;
    using namespace lambo::controls;
    const auto uses = [](const PedalConfig& pedal) {
        return pedal.mode == PedalMode::Analog && pedal.source &&
               (pedal.source->axis == LogicalAxis::RightX || pedal.source->axis == LogicalAxis::RightY);
    };
    std::lock_guard lock(pedal_mutex);
    return uses(pedal_profile.throttle) || uses(pedal_profile.brake);
}

void read_pedals() {
    auto& page = recompui::config::get_config("driving-controls");
    std::lock_guard lock(pedal_mutex);
    auto apply = [&page](const std::string& prefix, auto& pedal) {
        pedal.mode = static_cast<decltype(pedal.mode)>(std::get<uint32_t>(page.get_option_value(prefix + "mode")));
        const uint32_t axis = std::get<uint32_t>(page.get_option_value(prefix + "axis"));
        if (axis == 0) pedal.source.reset();
        else {
            pedal.source.emplace();
            pedal.source->axis = static_cast<lambo::controls::LogicalAxis>(axis - 1);
            pedal.source->direction = std::get<bool>(page.get_option_value(prefix + "negative")) ?
                lambo::controls::AxisDirection::Negative : lambo::controls::AxisDirection::Positive;
        }
        pedal.deadzone = float(std::get<double>(page.get_option_value(prefix + "deadzone")));
        pedal.saturation = float(std::get<double>(page.get_option_value(prefix + "saturation")));
    };
    apply("throttle_", pedal_profile.throttle);
    apply("brake_", pedal_profile.brake);
}
}

namespace {
// Pedal calibration as the merged Driving page needs it: the enum values and
// shaping a Config option needs, not the evaluator's source struct.
struct PedalOptionDefaults {
    uint32_t mode = 0;
    uint32_t axis = 0;
    bool negative = false;
    double deadzone = 0.0;
    double saturation = 1.0;
};

template <typename Pedal>
PedalOptionDefaults pedal_option_defaults(const Pedal& pedal) {
    PedalOptionDefaults defaults;
    defaults.mode = static_cast<uint32_t>(pedal.mode);
    if (pedal.source) {
        defaults.axis = 1 + uint32_t(pedal.source->axis);
        defaults.negative = pedal.source->direction == lambo::controls::AxisDirection::Negative;
    }
    defaults.deadzone = pedal.deadzone;
    defaults.saturation = pedal.saturation;
    return defaults;
}

// Short axis keys for the pedal "source" enum. Index 0 is the "None" sentinel,
// so a hardware axis option value is its index here (LX = 1 .. RT = 6).
constexpr const char* kPedalAxisNames[] = {"None", "LX", "LY", "RX", "RY", "LT", "RT"};
constexpr const char* kPedalAxisLabels[] = {"None", "Left stick X", "Left stick Y",
    "Right stick X", "Right stick Y", "Left trigger", "Right trigger"};

uint32_t pedal_mode_from_key(const std::string& key) { return key == "Analog" ? 1u : 0u; }

uint32_t pedal_axis_from_key(const std::string& key) {
    for (uint32_t value = 0; value < 7; ++value) {
        if (key == kPedalAxisNames[value]) return value;
    }
    return 0;
}

// Pedal calibration used to be stored in pedals.json. That file is no longer
// written. It is read at startup to fill the merged page's pedal option defaults
// so previously saved pedal settings survive; a value already stored in
// driving-controls.json wins, because Config overrides these defaults from the
// file. Returned null when there is no usable legacy file.
nlohmann::json read_legacy_pedals() {
    std::ifstream file(recomp::get_config_path() / "pedals.json");
    if (!file.good()) return nlohmann::json();
    nlohmann::json json;
    try {
        file >> json;
    } catch (const nlohmann::json::exception&) {
        return nlohmann::json();
    }
    return json.is_object() ? json : nlohmann::json();
}

void apply_legacy_pedal_defaults(const std::string& prefix, const nlohmann::json& json, PedalOptionDefaults& defaults) {
    if (!json.is_object()) return;
    const auto take_string = [&json, &prefix](const char* suffix, auto&& set) {
        const auto it = json.find(prefix + suffix);
        if (it != json.end() && it->is_string()) set(it->get<std::string>());
    };
    const auto take_bool = [&json, &prefix](const char* suffix, bool& out) {
        const auto it = json.find(prefix + suffix);
        if (it != json.end() && it->is_boolean()) out = it->get<bool>();
    };
    const auto take_number = [&json, &prefix](const char* suffix, double& out) {
        const auto it = json.find(prefix + suffix);
        if (it != json.end() && it->is_number()) out = it->get<double>();
    };
    take_string("mode", [&defaults](const std::string& key) { defaults.mode = pedal_mode_from_key(key); });
    take_string("axis", [&defaults](const std::string& key) { defaults.axis = pedal_axis_from_key(key); });
    take_bool("negative", defaults.negative);
    take_number("deadzone", defaults.deadzone);
    take_number("saturation", defaults.saturation);
}
}

// The pedals and driving-controls pages used to be separate tabs with separate
// files. They now share one Driving tab and driving-controls.json: pedal
// options first, then the Android gyro/auto-accelerate assists.
void create_frontend_driving_settings() {
    const auto legacy = lambo::controls::load_config();
    pedal_profile = lambo::controls::profile_for_guid(legacy.config, legacy.config.preferred_controller_guid);

    auto& page = recompui::config::create_config_tab("Driving", "driving-controls", true);

    auto add_pedal = [&page](const std::string& prefix, const std::string& label, const PedalOptionDefaults& pedal) {
        const std::string lower = prefix.substr(0, prefix.size() - 1);
        page.add_enum_option(prefix + "mode", label + " type",
            "Button: fully on or off, using the mapping in Controls.<br/><br/>"
            "Analog: press a trigger or stick part way. Player one, during races.",
            {{0, "Digital", "Button"}, {1, "Analog"}}, pedal.mode);
        std::vector<ConfigOptionEnumOption> axes;
        for (uint32_t axis = 0; axis < 7; ++axis) axes.emplace_back(axis, kPedalAxisNames[axis], kPedalAxisLabels[axis]);
        page.add_enum_option(prefix + "axis", label + " input", "Pick the trigger or stick to use on player one's controller.", axes, pedal.axis);
        page.add_bool_option(prefix + "negative", "Reverse " + lower + " direction", "Use the stick's left or up direction instead of right or down. Leave off for triggers.", pedal.negative);
        page.add_number_option(prefix + "deadzone", label + " deadzone", "How far to press before anything happens. Raise it if the pedal reacts when you are not touching it.", 0, .95, .01, 2, false, pedal.deadzone);
        page.add_number_option(prefix + "saturation", label + " full press point", "How far to press for full power. Lower it if you cannot reach full power.", .05, 1, .01, 2, false, pedal.saturation);
        for (const char* detail : {"axis", "negative", "deadzone", "saturation"})
            page.add_option_hidden_dependency(prefix + detail, prefix + "mode", 0u);
    };

    const nlohmann::json legacy_pedals = read_legacy_pedals();
    PedalOptionDefaults throttle = pedal_option_defaults(pedal_profile.throttle);
    PedalOptionDefaults brake = pedal_option_defaults(pedal_profile.brake);
    apply_legacy_pedal_defaults("throttle_", legacy_pedals, throttle);
    apply_legacy_pedal_defaults("brake_", legacy_pedals, brake);
    add_pedal("throttle_", "Throttle", throttle);
    add_pedal("brake_", "Brake", brake);

    // Steering response, player one, races only. Every default is the original
    // game's response; see docs/steering.md for the measured behaviour.
    const lambo::steering::Settings steering{};
    page.add_bool_option("steering_direct", "Direct steering response", "The car follows the stick at once, without the game's built-in steering delay or its reduced response to small movements at speed.", steering.direct);
    page.add_number_option("steering_game_deadzone", "Game steering deadzone", "Stick units the game ignores at center, out of 80. 4 is the original game.", 0, lambo::steering::kMaxDeadzone, 1, 0, false, double(steering.native_deadzone));
    page.add_number_option("steering_sensitivity", "Steering sensitivity", "Fraction of stick travel passed to the game. Lower values make full stick turn less sharply. 1.00 is the original game.", lambo::steering::kMinSensitivity, lambo::steering::kDefaultSensitivity, .01, 2, false, steering.sensitivity);
    page.add_number_option("steering_exponent", "Steering response curve", "Shapes stick response after the deadzone. Above 1 is finer near center; below 1 is sharper. 1.00 is the original game. Ignored while Direct steering response is on.", lambo::steering::kMinExponent, lambo::steering::kMaxExponent, .05, 2, false, steering.response_exponent);
    page.add_bool_option("steering_smoothing", "Steering smoothing", "Limits how quickly steering input can change. Off is the original game.", steering.smoothing);
    page.add_number_option("steering_smoothing_attack", "Steering attack rate", "Stick units per frame while turning further into a corner. Higher is faster.", lambo::steering::kMinSmoothingRate, lambo::steering::kMaxSmoothingRate, 1, 0, false, double(steering.smoothing_attack));
    page.add_number_option("steering_smoothing_release", "Steering centering rate", "Stick units per frame while returning toward center or reversing direction. Higher is faster.", lambo::steering::kMinSmoothingRate, lambo::steering::kMaxSmoothingRate, 1, 0, false, double(steering.smoothing_release));

    const lambo::camera::Settings camera{};
    page.add_bool_option("camera_stick", "Right stick camera", "Look around the car with the right stick during races. Off gives the right stick back to the direction buttons.<br/><br/>The handbrake also has its own button; see Controls. A right stick that you drive with in Controls keeps that use.", camera.stick);
    page.add_bool_option("camera_view_button", "Change view in a race", "During a race, the view button steps through the views: in car, close, far, high and wide. To open this menu from a race, pause first, or press the menu button.<br/><br/>Off makes the view button open this menu at any time.", camera.view_button);
    page.add_number_option("camera_sensitivity", "Camera speed", "How fast the right stick turns the camera.", lambo::camera::kMinSensitivity, lambo::camera::kMaxSensitivity, .05, 2, false, camera.sensitivity);
    page.add_number_option("camera_deadzone", "Camera deadzone", "How far to push the right stick before the camera moves. Raise it if the camera drifts while your thumb rests on the stick.", 0, lambo::camera::kMaxDeadzone, .05, 2, false, camera.deadzone);
    page.add_bool_option("camera_return", "Return behind the car", "The camera goes back to its place a second after you let go of the stick. Off keeps it where you leave it until you change the view.", camera.recentre);
    page.add_bool_option("camera_invert_x", "Invert camera left and right", "Reverse the sideways direction.", camera.invert_x);
    page.add_bool_option("camera_invert_y", "Invert camera up and down", "Reverse the up and down direction.", camera.invert_y);
    for (const char* id : {"camera_sensitivity", "camera_deadzone", "camera_return", "camera_invert_x", "camera_invert_y"})
        page.add_option_hidden_dependency(id, "camera_stick", false);

    // Only Android has the phone sensors this reads, so other builds keep the saved
    // values but do not show the rows.
#if defined(__ANDROID__)
    constexpr bool hide_gyro = false;
#else
    constexpr bool hide_gyro = true;
#endif
    page.add_bool_option("gyro", "Gyro steering", "Steer by tilting your Android phone. Hold it comfortably as a race starts or resumes; that position becomes straight ahead. Player one only.", false, hide_gyro);
    page.add_bool_option("auto_accelerate", "Auto-accelerate", "Accelerate for you during races. Hold the brake to slow down. Player one only.", false);
    page.add_number_option("gyro_range", "Tilt for full steering (degrees)", "Smaller angles make steering more sensitive.", 15, 90, 5, 0, false, 35, hide_gyro);
    page.add_number_option("gyro_deadzone", "Gyro deadzone (degrees)", "Ignore small movements around the center.", 0, 10, 1, 0, false, 2, hide_gyro);
    page.add_bool_option("gyro_invert", "Invert gyro steering", "Reverse the steering direction.", false, hide_gyro);

    add_feedback_options(page);

    // Show a detail only while the choice it belongs to is on.
    page.add_option_hidden_dependency("steering_exponent", "steering_direct", true);
    for (const char* id : {"steering_smoothing_attack", "steering_smoothing_release"})
        page.add_option_hidden_dependency(id, "steering_smoothing", false);
    for (const char* id : {"gyro_range", "gyro_deadzone", "gyro_invert"})
        page.add_option_hidden_dependency(id, "gyro", false);
    recompui::config::set_tab_layout("driving-controls", {"How the car responds to player one's controls during races. The camera options are for every player. To change which button does what, open the Controls tab.<br/><br/>Choose Apply to save your changes.", {
        {"Assists", {{"auto_accelerate"}, {"gyro"}, {"gyro_range"}, {"gyro_deadzone"}, {"gyro_invert"}}},
        {"Steering", {{"steering_sensitivity"}, {"steering_direct"}}},
        {"Camera", {{"camera_stick"}, {"camera_view_button"}, {"camera_sensitivity"}, {"camera_deadzone"}, {"camera_return"},
                    {"camera_invert_x"}, {"camera_invert_y"}}},
        {"Pedals", {{"throttle_mode"}, {"throttle_axis"}, {"throttle_negative"}, {"throttle_deadzone"}, {"throttle_saturation"},
                    {"brake_mode"}, {"brake_axis"}, {"brake_negative"}, {"brake_deadzone"}, {"brake_saturation"}}},
        {"Force feedback", {{"wheel_feedback"}, {"wheel_strength"}, {"wheel_damping"}, {"wheel_deadzone"}, {"wheel_reverse"},
                            {"trigger_rumble"}, {"adaptive_triggers"}}},
        {"advanced steering", {{"steering_game_deadzone"}, {"steering_exponent"}, {"steering_smoothing"},
                               {"steering_smoothing_attack"}, {"steering_smoothing_release"}}, true},
    }});
    const auto read_merged_page = [] {
        read_driving_settings();
        read_pedals();
        read_steering();
        read_camera();
        read_feedback_options();
    };
    page.set_load_callback(read_merged_page);
    page.set_save_callback(read_merged_page);
}

void driving_sensor_event(const SDL_Event& event) {
    if (event.type == SDL_APP_WILLENTERBACKGROUND) {
        app_foreground = false;
        was_active = false;
        close_phone_sensors();
    } else if (event.type == SDL_APP_DIDENTERFOREGROUND) {
        app_foreground = true;
    } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        window_focused = false;
        was_active = false;
        close_phone_sensors();
    } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
        window_focused = true;
    }

    if (event.type != SDL_SENSORUPDATE) return;
    // Android's SDL2 backend supplies zero hardware timestamps. Event freshness
    // uses SDL's millisecond clock instead, including unsigned wraparound.
    if (phone_gyro && event.sensor.which == SDL_SensorGetInstanceID(phone_gyro)) {
        gyro_event_time = event.sensor.timestamp;
        have_gyro_event = true;
    }
    if (phone_accel && event.sensor.which == SDL_SensorGetInstanceID(phone_accel)) {
        accel_event_time = event.sensor.timestamp;
        have_accel_event = true;
    }
}

void sample_frontend_driving_assists() {
    const Uint32 now = SDL_GetTicks();
    const bool can_listen = app_foreground && window_focused && SDL_GetKeyboardFocus() != nullptr;
    const bool active = lambo::driving::racing() && !lambo::input_gate::guest_input_suppressed() &&
                        can_listen;
    lambo::driving::Demand demand{};
    demand.auto_accelerate = active && driving_settings.auto_accelerate;

    if (!driving_settings.gyro || !can_listen) {
        close_phone_sensors();
    } else {
        ensure_phone_sensors(now);
        if (sensor_sample_time == 0) sensor_sample_time = now;
        if (active && active != was_active) tilt.recenter();
        if (active && driving_settings.gyro && phone_gyro && phone_accel) {
            float gyro[3]{}, accel[3]{};
            const float dt = float(now - sensor_sample_time) / 1000.0f;
            sensor_sample_time = now;
            if (dt > 0) {
                const bool fresh = have_gyro_event && have_accel_event &&
                    now - gyro_event_time < 250u && now - accel_event_time < 250u;
                if (fresh && SDL_SensorGetData(phone_gyro, gyro, 3) == 0 &&
                    SDL_SensorGetData(phone_accel, accel, 3) == 0) {
                    motion_valid = tilt.sample(gyro[2], accel[0], accel[1], dt);
                } else {
                    motion_valid = false;
                }
            }
            demand.gyro_valid = motion_valid;
            demand.steering = tilt.steering(driving_settings);
        } else {
            motion_valid = false;
            if (active != was_active && !active) tilt.recenter();
            sensor_sample_time = now;
        }
    }
    was_active = active;
    lambo::driving::publish(demand);
}

std::uint16_t sample_viewer_keys() {
    if (!lambo::viewer::on_screen() || lambo::input_gate::guest_input_suppressed() || !window_focused) return 0;
    const Uint8* down = SDL_GetKeyboardState(nullptr);
    std::uint16_t out = 0;
    for (const ViewerKey& key : kViewerKeys) if (down[key.key]) out |= key.button;
    return out;
}

bool sample_frontend_camera(int player) {
    if (lambo::showroom::active() && player == lambo::showroom::choosing_player()) {
        lambo::camera::Stick stick;
        const bool usable = !lambo::input_gate::guest_input_suppressed() && players::get_player_is_assigned(player) && players::get_player(player).controller;
        if (usable) get_right_analog(player, &stick.x, &stick.y);
        const float dead = lambo::camera::settings().deadzone;
        const auto past = [dead](float value) { return std::abs(value) <= dead ? 0.0f : (value - std::copysign(dead, value)) / (1 - dead); };
        lambo::showroom::publish_stick(past(stick.x), past(stick.y));
        lambo::camera::publish_stick(player, {});
        return usable;
    }
    // The stick presses the C buttons here, which move the photo mode's camera.
    if (lambo::viewer::on_screen() || !lambo::camera::stick_active(player) || lambo::input_gate::guest_input_suppressed() ||
        !lambo::camera::settings().stick || !players::get_player_is_assigned(player) ||
        !players::get_player(player).controller) {
        lambo::camera::publish_stick(player, {});
        return false;
    }
    const int profile = profiles::get_input_profile_for_player(player, InputDevice::Controller);
    if (profile < 0 || drives_with_right_stick(player, profile)) {
        lambo::camera::publish_stick(player, {});
        return false;
    }
    lambo::camera::Stick stick;
    get_right_analog(player, &stick.x, &stick.y);
    lambo::camera::publish_stick(player, stick);
    return true;
}

namespace {
// A release belongs to whoever took the press. Main thread only.
std::array<std::optional<SDL_JoystickID>, lambo::camera::kPlayers> held_view_buttons;
bool held_view_key = false;

bool release_camera_event(const SDL_Event& event) {
    const auto release = [](SDL_JoystickID which) {
        for (auto& held : held_view_buttons)
            if (held == which) { held.reset(); return true; }
        return false;
    };
    if (event.type == SDL_CONTROLLERDEVICEREMOVED) release(event.cdevice.which);
    if (event.type == SDL_CONTROLLERBUTTONUP && event.cbutton.button == SDL_CONTROLLER_BUTTON_BACK)
        return release(event.cbutton.which);
    if (held_view_key && event.key.keysym.scancode == SDL_SCANCODE_V) {
        if (event.type == SDL_KEYDOWN && event.key.repeat) return true;
        if (event.type == SDL_KEYUP) { held_view_key = false; return true; }
    }
    return false;
}
} // namespace

bool handle_camera_event(const SDL_Event& event) {
    if (lambo::showroom::active() && !lambo::input_gate::guest_input_suppressed()) {
        if (event.type == SDL_MOUSEMOTION && (event.motion.state & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK)))
            lambo::showroom::drag(float(event.motion.xrel), float(event.motion.yrel));
        if (event.type == SDL_MOUSEWHEEL) lambo::showroom::wheel(event.wheel.preciseY);
    }
    if (release_camera_event(event)) return true;
    const bool button = event.type == SDL_CONTROLLERBUTTONDOWN && event.cbutton.button == SDL_CONTROLLER_BUTTON_BACK;
    const bool key = event.type == SDL_KEYDOWN && !event.key.repeat && event.key.keysym.scancode == SDL_SCANCODE_V;
    if ((!button && !key) || lambo::input_gate::guest_input_suppressed() || binding::is_binding() ||
        !lambo::camera::settings().view_button) return false;
    for (int player = 0; player < lambo::camera::kPlayers; ++player) {
        if (!lambo::camera::view_active(player) || !players::get_player_is_assigned(player)) continue;
        const auto& assigned = players::get_player(player);
        InputField field;
        if (button) {
            if (!assigned.controller ||
                SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(assigned.controller)) != event.cbutton.which) continue;
            field = InputField::controller_digital(SDL_CONTROLLER_BUTTON_BACK);
        } else {
            if (!assigned.keyboard_enabled) continue;
            field = InputField::keyboard(SDL_SCANCODE_V);
        }
        // A player who bound it to an N64 button keeps that.
        const int profile = profiles::get_input_profile_for_player(player, button ? InputDevice::Controller : InputDevice::Keyboard);
        if (profile >= 0 && any_game_binding(profile, [&](GameInput, const InputField& bound) { return bound == field; }))
            return false;
        lambo::camera::request_view(player);
        if (button) held_view_buttons[player] = event.cbutton.which;
        else held_view_key = true;
        return true;
    }
    return false;
}

EventRoute route_event(const SDL_Event& event, bool started, bool overlay_open) {
    // In a race Select is the camera's, although the menu toggle is bound to it.
    // So the camera is asked first, except for a press while the overlay is open.
    if (started && (overlay_open ? release_camera_event(event) : handle_camera_event(event))) return EventRoute::Used;

    // F1 is the port's shortcut for the options overlay. Physical menu actions
    // otherwise belong to the shared frontend bindings: controller buttons are
    // resolved there, and keyboard events are translated from player one's
    // keyboard menu profile before matching.
    const bool menu_button =
        event.type == SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym == SDLK_F1;
    SDL_Event translated = event;
    translate_keyboard_menu_event(translated);
    const bool keyboard_toggle =
        translated.type == SDL_KEYDOWN && translated.key.keysym.sym == SDLK_ESCAPE;
    const bool controller_menu_toggle =
        translated.type == SDL_CONTROLLERBUTTONDOWN && recompui::is_config_open_event(translated);
    if ((menu_button || controller_menu_toggle) && started) return EventRoute::ToggleSettings;
    if (keyboard_toggle && !event.key.repeat && started && !overlay_open) return EventRoute::OpenSettings;
    return EventRoute::Frontend;
}

void ensure_handbrake_binding() {
    constexpr char migration[] = "lambo_left_stick_handbrake";
    if (profiles::has_migration(migration)) return;
    const InputField button = InputField::controller_digital(SDL_CONTROLLER_BUTTON_LEFTSTICK);
    for (int profile = 0; profile < profiles::get_input_profile_count(); ++profile) {
        if (profiles::get_input_profile_device(profile) != InputDevice::Controller) continue;
        size_t empty = num_bindings_per_input;
        bool only_right_stick = false;
        for (size_t binding = 0; binding < num_bindings_per_input; ++binding) {
            const auto& field = profiles::get_input_binding(profile, GameInput::C_RIGHT, binding);
            if (field.is_empty()) { if (empty == num_bindings_per_input) empty = binding; }
            else if (is_right_stick(field)) only_right_stick = true;
            else { only_right_stick = false; break; }
        }
        if (!only_right_stick || empty == num_bindings_per_input ||
            any_game_binding(profile, [&](GameInput, const InputField& bound) { return bound == button; })) continue;
        profiles::set_input_binding(profile, GameInput::C_RIGHT, empty, button);
    }
    // The marker and the bindings are in one file. When this save fails, a later
    // save writes both, and without one the next launch tries again.
    profiles::add_migration(migration);
    if (!profiles::save_controls_config(lambo::config::app_config_dir() / "controls-framework.json"))
        LAMBO_LOG_WARN("input", "Could not save the left-stick handbrake; it lasts for this session\n");
}

void configure_frontend_input_defaults() {
    using namespace lambo::controls;
    const auto defaults = default_profile();
    for (size_t target = 0; target < digital_target_count; ++target) {
        std::vector<InputField> fields;
        for (const auto& binding : defaults.digital[target]) {
            if (const auto* button = std::get_if<ButtonSource>(&binding))
                fields.push_back(InputField::controller_digital(SDL_GameControllerButton(button->button)));
            else if (const auto* axis = std::get_if<AxisHalfSource>(&binding))
                fields.push_back(InputField::controller_analog(SDL_GameControllerAxis(axis->axis), axis->direction == AxisDirection::Positive));
        }
        set_default_mapping_for_controller(targets[target], fields);
    }
    for (const auto& menu : keyboard_menu_defaults) {
        set_default_mapping_for_keyboard(menu.input, {InputField::keyboard(menu.key)});
    }
}

void ensure_keyboard_menu_bindings() {
    const int profile = profiles::get_or_create_mp_keyboard_profile_index(0);
    // Profiles saved before keyboard menu actions existed have the whole menu
    // group blank. Seed that state once; after defaults exist, an individually
    // cleared action is a user's choice and must not reappear on the next launch.
    bool legacy_empty_group = true;
    for (const auto& menu : keyboard_menu_defaults)
        for (size_t binding = 0; binding < num_bindings_per_input; ++binding)
            legacy_empty_group &= profiles::get_input_binding(profile, menu.input, binding).is_empty();
    for (const auto& menu : keyboard_menu_defaults) {
        // The pre-fix shared defaults used F15/F16/F17, which most keyboards do
        // not have. Migrate only that exact stock binding; custom choices stay put.
        const int legacy_key = menu.input == GameInput::BACK_MENU ? SDL_SCANCODE_F15 :
            menu.input == GameInput::TAB_LEFT_MENU ? SDL_SCANCODE_F16 :
            menu.input == GameInput::TAB_RIGHT_MENU ? SDL_SCANCODE_F17 : 0;
        bool legacy_stock = legacy_key != 0;
        if (legacy_stock) {
            legacy_stock = profiles::get_input_binding(profile, menu.input, 0) == InputField::keyboard(SDL_Scancode(legacy_key));
            for (size_t binding = 1; binding < num_bindings_per_input; ++binding)
                legacy_stock &= profiles::get_input_binding(profile, menu.input, binding).is_empty();
        }

        if (!legacy_empty_group && !legacy_stock) continue;
        profiles::clear_input_binding(profile, menu.input);
        profiles::set_input_binding(profile, menu.input, 0, InputField::keyboard(menu.key));
    }
}

void translate_keyboard_menu_event(SDL_Event& event) {
    if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) return;
    const int profile = profiles::get_or_create_mp_keyboard_profile_index(0);
    const auto key = event.key.keysym.scancode;
    for (const auto& menu : keyboard_menu_defaults) {
        if (keyboard_binding_matches(profile, menu.input, key)) {
            event.key.keysym.sym = SDL_Keycode(menu.action->sdl);
            return;
        }
    }

    // Canonical menu keycodes are action results, not hardcoded physical keys.
    // If no current keyboard binding produced one, do not let the raw key act
    // as a second fixed mapping inside RmlUi.
    for (const auto& menu : keyboard_menu_defaults) {
        if (event.key.keysym.sym == menu.action->sdl) {
            event.key.keysym.sym = SDLK_UNKNOWN;
            return;
        }
    }
}

void load_controller_mappings() {
    constexpr char filename[] = "gamecontrollerdb.txt";
    const auto load = [](const std::filesystem::path& file) {
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error)) return;
        const auto utf8 = lambo::paths::path_to_utf8(file);
        const int added = SDL_GameControllerAddMappingsFromFile(utf8.c_str());
        if (added < 0) {
            LAMBO_LOG_WARN("input", "Could not load controller mappings from %s: %s\n",
                           utf8.c_str(), SDL_GetError());
        } else {
            LAMBO_LOG_INFO("input", "Read controller mappings from %s (%d new mappings)\n",
                           utf8.c_str(), added);
        }
    };

    const auto profile_file = lambo::paths::app_config_dir() / filename;
#if !defined(__ANDROID__)
    if (const auto& executable_dir = lambo::paths::executable_dir()) {
        const auto executable_file = *executable_dir / filename;
        load(executable_file);
        std::error_code error;
        if (executable_file == profile_file ||
            std::filesystem::equivalent(executable_file, profile_file, error)) return;
    }
#endif
    load(profile_file);
}

namespace {
// Player one's controller is chosen automatically until the player confirms the
// Assign Players dialog, which stamps every player anew.
std::chrono::high_resolution_clock::duration automatic_assignment{};

bool player_one_is_automatic() {
    return players::get_number_of_assigned_players() == 1 &&
           players::get_player(0).last_button_press_timestamp == automatic_assignment;
}

// Share the framework hotplug path so sensors and profile registration agree.
void add_controller(SDL_Event event) {
    const int device = event.cdevice.which;
    // Match the legacy SDL GUID against the actual device. Never replace a
    // profile choice already saved by the framework.
    if (auto* probe = SDL_GameControllerOpen(device)) {
        char guid[33]{};
        SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(probe)), guid, sizeof(guid));
        const auto identity = profiles::get_guid_from_sdl_controller(probe);
        const int imported = profiles::get_input_profile_by_key(std::string("legacy-") + guid);
        if (imported >= 0 && profiles::get_controller_by_guid(identity) < 0)
            profiles::add_controller(identity, imported);
        SDL_GameControllerClose(probe);
    }
    handle_event(event);
}

SDL_GameController* preferred_controller() {
    const auto legacy = lambo::controls::load_config();
    SDL_GameController* selected = nullptr;
    for (int device = 0; device < SDL_NumJoysticks(); ++device) {
        auto* controller = get_controller_from_joystick_id(SDL_JoystickGetDeviceInstanceID(device));
        if (!controller || !SDL_GameControllerGetAttached(controller)) continue;
        char guid[33]{};
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(device), guid, sizeof(guid));
        if (!selected || legacy.config.preferred_controller_guid == guid) selected = controller;
    }
    return selected;
}

// A controller that disconnected has a new SDL identity when it returns.
void return_controller_to_its_player() {
    const int count = int(players::get_number_of_assigned_players());
    for (int device = 0; device < SDL_NumJoysticks(); ++device) {
        auto* controller = get_controller_from_joystick_id(SDL_JoystickGetDeviceInstanceID(device));
        if (!controller || !SDL_GameControllerGetAttached(controller)) continue;
        int owner = -1;
        for (int player = 0; player < count; ++player) {
            auto* assigned = players::get_player(player).controller;
            if (assigned == controller) { owner = -1; break; }
            if (owner < 0 && assigned && !SDL_GameControllerGetAttached(assigned) &&
                profiles::get_guid_from_sdl_controller(assigned).hash ==
                    profiles::get_guid_from_sdl_controller(controller).hash) owner = player;
        }
        if (owner >= 0) players::set_player_controller(owner, controller);
    }
}
} // namespace

void initialize_frontend_controllers() {
    for (int device = 0; device < SDL_NumJoysticks(); ++device) {
        if (!SDL_IsGameController(device)) continue;
        SDL_Event added{};
        added.type = SDL_CONTROLLERDEVICEADDED;
        added.cdevice.which = device;
        add_controller(added);
    }
    playerassignment::start();
    if (auto* selected = preferred_controller()) playerassignment::add_controller_player(selected);
    else playerassignment::add_keyboard_player();
    playerassignment::commit_player_assignment();
    automatic_assignment = players::get_player(0).last_button_press_timestamp;
}

void handle_controller_device_event(const SDL_Event& event) {
    SDL_Event copy = event;
    if (event.type == SDL_CONTROLLERDEVICEADDED) add_controller(copy);
    else handle_event(copy);
    if (!player_one_is_automatic()) {
        return_controller_to_its_player();
        return;
    }
    auto* current = players::get_player(0).controller;
    if (current && SDL_GameControllerGetAttached(current)) return;
    auto* selected = preferred_controller();
    if (selected == current) return;
    players::set_player_controller(0, selected);
    LAMBO_LOG_INFO("input", "Player one now uses %s\n", selected ? "a controller" : "the keyboard");
}

lambo::controls::EvaluatedState sample_frontend_pedals() {
    if (!players::get_player_is_assigned(0)) return {};
    auto* controller = players::get_player(0).controller;
    if (!controller || !SDL_GameControllerGetAttached(controller)) return {};
    lambo::controls::RawState raw{};
    for (int axis = 0; axis < 6; ++axis) raw.axes[axis] = SDL_GameControllerGetAxis(controller, SDL_GameControllerAxis(axis));
    std::lock_guard lock(pedal_mutex);
    return lambo::controls::evaluate(pedal_profile, raw);
}

void import_frontend_profiles() {
    using namespace lambo::controls;
    const auto legacy = load_config();
    if (legacy.status != LoadStatus::Loaded) return;
    for (const auto& [guid, profile] : legacy.config.profiles) {
        const int index = profiles::add_input_profile("legacy-" + guid, "Imported " + guid.substr(0, 8), InputDevice::Controller, true);
        profiles::reset_profile_bindings(index, InputDevice::Controller);
        for (size_t target = 0; target < digital_target_count; ++target) {
            profiles::clear_input_binding(index, targets[target]);
            const auto& bindings = profile.digital[target];
            for (size_t i = 0; i < std::min(bindings.size(), num_bindings_per_input); ++i) {
                InputField field{};
                if (const auto* button = std::get_if<ButtonSource>(&bindings[i]))
                    field = InputField::controller_digital(SDL_GameControllerButton(button->button));
                else if (const auto* axis = std::get_if<AxisHalfSource>(&bindings[i]))
                    field = InputField::controller_analog(SDL_GameControllerAxis(axis->axis), axis->direction == AxisDirection::Positive);
                profiles::set_input_binding(index, targets[target], i, field);
            }
        }
        for (size_t axis = 0; axis < 2; ++axis) {
            const GameInput pos = axis == 0 ? GameInput::X_AXIS_POS : GameInput::Y_AXIS_POS;
            const GameInput neg = axis == 0 ? GameInput::X_AXIS_NEG : GameInput::Y_AXIS_NEG;
            profiles::clear_input_binding(index, pos);
            profiles::clear_input_binding(index, neg);
            if (profile.analog[axis]) {
                const auto& source = *profile.analog[axis];
                const bool positive = !source.invert;
                profiles::set_input_binding(index, pos, 0, InputField::controller_analog(SDL_GameControllerAxis(source.axis), positive));
                profiles::set_input_binding(index, neg, 0, InputField::controller_analog(SDL_GameControllerAxis(source.axis), !positive));
            }
        }
    }
    profiles::save_controls_config(lambo::config::app_config_dir() / "controls-framework.json");
}
}
