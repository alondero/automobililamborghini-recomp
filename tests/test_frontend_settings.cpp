#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <optional>
#include <set>
#include <stdexcept>
#include <cstdlib>
#include "lambo_config.h"
#include "viewer_off.h"
#include "lambo_driving_assists.h"
#include "lambo_input_gate.h"
#include "lambo_settings_revision.h"
#include "lambo_cheats.h"
#include "lambo_player_name.h"
#include "lambo_camera_control.h"
#include "lambo_physics.h"
#include "lambo_steering.h"
#include "lambo_paths.h"
#include "ui/lambo_ui.h"
#include "ui/lambo_frontend_input.h"
#include "ui/lambo_feedback.h"
#include "ui/lambo_frontend_settings.h"
#include "ui/lambo_settings_prompts.h"
#include "ui/lambo_frontend_overlay.h"
#include "librecomp/config.hpp"
#include "librecomp/game.hpp"
#include "recompui/config.h"
#include "lambo_rt_shadow_feedback.h"
#include "recompinput/profiles.h"
#include "recompinput/prompt.h"
#include "recompinput/input_events.h"
#include "recompinput/input_state.h"

SDL_Window* window = nullptr;
std::vector<recomp::GameEntry> supported_games;
static void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

namespace {
int preset_prompts = 0;
std::string preset_review;
std::function<void()> preset_apply;
std::function<void()> preset_cancel;
void require_preset_prompt() {
    require(preset_prompts == 1 && preset_apply && preset_cancel,
            "preset selection did not open exactly one review prompt");
}
void confirm_preset_prompt() {
    require_preset_prompt();
    preset_apply();
    preset_prompts = 0;
}
void cancel_preset_prompt() {
    require_preset_prompt();
    preset_cancel();
    preset_prompts = 0;
}
}

// The car that the feedback sees. The camera sees none.
static std::optional<LamboVehicleTelemetry> feedback_car;
namespace lambo::physics {
std::optional<LamboVehicleTelemetry> latest_sample(int) { return std::nullopt; }
std::optional<LamboVehicleTelemetry> telemetry(int player) { return player == 1 ? feedback_car : std::nullopt; }
}

namespace lambo::ui {
void open_preset_review_prompt(const std::string&, const std::string& review_text,
                                     const std::function<void()>& apply_action,
                                     const std::function<void()>& cancel_action) {
    ++preset_prompts;
    preset_review = review_text;
    preset_apply = apply_action;
    preset_cancel = cancel_action;
}
}

static void set_environment(const char* key, const std::string& value) {
#if defined(_WIN32)
    _putenv_s(key, value.c_str());
#else
    setenv(key, value.c_str(), 1);
#endif
}

// The registered picker entries, so the test reads the port's preset table
// instead of restating it.
static const std::vector<recomp::config::ConfigOptionEnumOption>& window_size_choices(const recomp::config::Config& graphics) {
    const auto& schema = graphics.get_config_schema();
    const auto& option = schema.options.at(schema.options_by_id.at("window_size"));
    return std::get<recomp::config::ConfigOptionEnum>(option.variant).options;
}

// The index of a picker entry, which is what get_enum_option_disabled takes.
// Values and indices currently coincide, but the disabled state is recorded by
// index, so resolve it instead of assuming they match.
static uint32_t window_size_index(const recomp::config::Config& graphics, const std::string& key) {
    uint32_t index = 0;
    for (const auto& choice : window_size_choices(graphics)) {
        if (choice.key == key) return index;
        ++index;
    }
    throw std::runtime_error("missing window size choice: " + key);
}

// Resolve a window-size picker entry by its display key (e.g. "1920x1080" or
// "Custom") straight from the registered schema.
static uint32_t window_size_choice(const recomp::config::Config& graphics, const std::string& key) {
    for (const auto& choice : window_size_choices(graphics)) {
        if (choice.key == key) return choice.value;
    }
    throw std::runtime_error("missing window size choice: " + key);
}

// Defined in recompui's base/ui_state.cpp. Declared here so the menu-action
// resolver's controller bindings can be checked without a render context.
int cont_button_to_key(SDL_ControllerButtonEvent& button);

// Optional measurement of the old/new hidden-settings trigger. This excludes
// rendering and event polling, so it measures schema work, not frame times.
// The Driving tab, the race gate and real SDL controllers, joined as in the game.
static void check_trigger_feedback() {
    struct Pad { int left = 0, right = 0, reports = 0; Uint8 left_effect = 0; } xbox, sony;
    const auto attach = [](Pad& pad, const char* name, Uint16 vendor, Uint16 product, bool dualsense) {
        SDL_VirtualJoystickDesc desc{};
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        desc.naxes = 6;
        desc.nbuttons = 15;
        desc.name = name;
        desc.vendor_id = vendor;
        desc.product_id = product;
        desc.userdata = &pad;
        if (dualsense) desc.SendEffect = [](void* data, const void* report, int size) -> int {
            auto& seen = *static_cast<Pad*>(data);
            ++seen.reports;
            seen.left_effect = size == 47 ? static_cast<const Uint8*>(report)[21] : 0xFF;
            return 0;
        };
        else desc.RumbleTriggers = [](void* data, Uint16 left, Uint16 right) -> int {
            auto& seen = *static_cast<Pad*>(data);
            seen.left = left;
            seen.right = right;
            return 0;
        };
        const int device = SDL_JoystickAttachVirtualEx(&desc);
        require(device >= 0 && SDL_IsGameController(device), "feedback controller attach");
        return SDL_GameControllerOpen(device);
    };
    SDL_GameController* pads[] = {attach(xbox, "Virtual impulse", 0x045E, 0x0B12, false),
                                  attach(sony, "Virtual DualSense", 0x054C, 0x0CE6, true)};
    require(pads[0] && pads[1], "feedback controller open");

    auto& driving = recompui::config::get_config("driving-controls");
    for (const char* id : {"wheel_feedback", "trigger_rumble", "adaptive_triggers"})
        require(!std::get<bool>(driving.get_option_value(id)), "feedback must default off");
    const bool single = recompinput::players::is_single_player_mode();
    recompinput::players::set_single_player_mode(true);
    LamboVehicleTelemetry car{};
    car.update = 1;
    car.speed = 60;
    car.brake = 1;
    for (auto& wheel : car.wheel) { wheel.grounded = 1; wheel.load = 1; }
    car.wheel[2].spin = 5;
    feedback_car = car;
    lambo::driving::set_racing(true);
    lambo::input_gate::set_ui_capture(false);
    lambo::ui::update_feedback();
    require(xbox.right == 0 && sony.reports == 0, "feedback ran while it was off");

    driving.set_option_value("trigger_rumble", true);
    driving.set_option_value("adaptive_triggers", true);
    lambo::ui::update_feedback();
    require(xbox.right == 0 && sony.reports == 0, "unapplied feedback ran");
    require(driving.save_config(), "feedback settings save");
    lambo::ui::update_feedback();
    require(xbox.right > 0 && xbox.left > 0, "a lockup and wheelspin did not reach the triggers");
    require(sony.reports == 1 && sony.left_effect == 0x06, "the lockup did not reach the DualSense");

    const auto silent = [&] { return xbox.left == 0 && xbox.right == 0 && sony.left_effect == 0x05; };
    const auto stops = [&](auto close, auto open, const char* message) {
        close();
        lambo::ui::update_feedback();
        require(silent(), message);
        open();
        lambo::ui::update_feedback();
        require(!silent(), "feedback did not come back");
    };
    stops([] { feedback_car.reset(); }, [&] { feedback_car = car; }, "feedback without a fresh sample");
    stops([] { lambo::driving::set_racing(false); }, [] { lambo::driving::set_racing(true); }, "feedback outside a race");
    lambo::ui::stop_feedback();
    require(silent(), "exit left the triggers on");

    lambo::driving::set_racing(false);
    feedback_car.reset();
    driving.set_option_value("trigger_rumble", false);
    driving.set_option_value("adaptive_triggers", false);
    require(driving.save_config(), "feedback settings restore");
    recompinput::players::set_single_player_mode(single);
    for (auto* pad : pads) {
        const auto id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
        SDL_GameControllerClose(pad);
        for (int i = SDL_NumJoysticks() - 1; i >= 0; --i)
            if (SDL_JoystickGetDeviceInstanceID(i) == id) SDL_JoystickDetachVirtual(i);
    }
}

static void benchmark_hidden_settings() {
    constexpr int presentations = 10000;
    for (bool force : {true, false}) {
        int checks = 0;
        lambo::ui::refresh_frontend_settings(true);
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < presentations; ++i)
            checks += lambo::ui::refresh_frontend_settings(force);
        const double ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        std::cout << (force ? "forced schema checks" : "unchanged visible menu") << ": "
                  << presentations << " presentations; checks=" << checks << " elapsed_ms=" << ms << '\n';
        require(checks == (force ? presentations : 0), "unchanged menu performed schema work");
    }
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.keysym.scancode = SDL_SCANCODE_X;
    constexpr int iterations = 10000;
    for (bool narrowed : {false, true}) {
        int refreshes = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < iterations; ++i) {
            const bool refresh = narrowed ? recompui::is_config_open_event(event) :
                (event.type == SDL_KEYDOWN && !event.key.repeat) || event.type == SDL_CONTROLLERBUTTONDOWN;
            if (refresh) {
                lambo::ui::refresh_frontend_settings();
                ++refreshes;
            }
        }
        const double ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        std::cout << (narrowed ? "menu inputs" : "all presses") << ": " << iterations
                  << " gameplay keydowns; refreshes=" << refreshes << " elapsed_ms=" << ms << '\n';
    }
}

// A launch-time override must reach the page without being saved by an Apply that
// did not touch it. Also covers a startup file whose values all have names.
static void check_launch_values(const std::filesystem::path& path) {
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    lambo::paths::set_executable_dir(path);
    lambo::paths::set_portable_forced(true);
    recomp::register_config_path(path);
    const nlohmann::json initial = {{"menu_stick_sensitivity", 1.2}, {"slip_rumble", false}, {"show_launcher", false},
        {"no_lod", true}, {"no_lod_circuit", {true, true, true, false, false, false}}, {"draw_distance", 1.5}};
    { std::ofstream file(path / "graphics.json"); file << initial; }
    set_environment("LAMBO_MENU_STICK_SENSITIVITY", "2.0");
    set_environment("LAMBO_PLAYER_CONFIG", (path / "player.json").string());
    lambo::config::load_and_apply_graphics();
    lambo::ui::create_frontend_settings([] { recompui::config::create_mods_tab(); });

    // A layout that misnames or repeats a row fails at startup and changes nothing.
    const auto rejects = [](std::vector<recompui::config::OptionLayout> options) {
        const auto before = recompui::config::get_tab_layout("enhancements").sections.size();
        try {
            recompui::config::set_tab_layout("enhancements", {"", {{"Broken", std::move(options)}}});
        } catch (const std::runtime_error&) {
            return recompui::config::get_tab_layout("enhancements").sections.size() == before;
        }
        return false;
    };
    require(rejects({{"no_such_option"}}), "a layout accepted an unknown option");
    require(rejects({{"race_cars"}, {"race_cars"}}), "a layout accepted a repeated option");

    recompui::config::finalize();
    lambo::ui::refresh_frontend_settings(true);
    auto& general = recompui::config::get_general_config();
    const auto stored = [&] {
        lambo::config::flush_pending_graphics_updates();
        nlohmann::json saved;
        std::ifstream file(path / "graphics.json");
        file >> saved;
        return saved;
    };
    require(std::get<double>(general.get_option_value("menu_stick_sensitivity")) == 200.0,
            "the page does not show the launch-time stick override");
    const double rumble = std::get<double>(general.get_option_value("rumble_strength"));
    general.set_option_value("rumble_strength", rumble == 50.0 ? 60.0 : 50.0);
    const auto revision = lambo::settings::revision();
    require(general.save_config(), "unrelated General Apply failed");
    require(lambo::settings::revision() == revision, "unrelated General Apply called a port setter");
    general.set_option_value("name", std::string("RACER"));
    require(general.save_config(), "player name Apply failed");
    const auto after_apply = stored();
    for (const char* key : {"menu_stick_sensitivity", "slip_rumble", "show_launcher"})
        require(after_apply.at(key) == initial.at(key), "unrelated General Apply rewrote a stored setting");
    // Editing the option itself is a real change and is saved.
    general.set_option_value("menu_stick_sensitivity", 150.0);
    require(general.save_config() && stored().at("menu_stick_sensitivity") == 1.5, "stick sensitivity edit was not saved");

    // No Custom entry was offered. An unnamed value that appears later selects no
    // entry, is not overwritten by showing the page, and gives way to a pick.
    auto& enhancements = recompui::config::get_config("enhancements");
    const auto selected = [&](const char* id) {
        const auto index = enhancements.get_config_schema().options_by_id.at(id);
        const auto value = std::get<uint32_t>(enhancements.get_option_value(id));
        std::string key;
        for (const auto& entry : enhancements.get_option_config<recomp::config::ConfigOptionEnum>(index).options) {
            require(entry.key != "Custom", "Custom was offered without a hand-edited value");
            if (entry.value == value) key = entry.key;
        }
        return key;
    };
    require(selected("track_detail") == "Enhanced" && selected("draw_distance") == "Far", "startup choices");
    lambo::config::set_no_lod_circuit(4, true);
    lambo::config::set_global_draw_distance(2.25);
    lambo::ui::refresh_frontend_settings();
    require(selected("track_detail").empty() && selected("draw_distance").empty(), "an unnamed value was shown as a named one");
    require(lambo::config::no_lod_circuit(4) && lambo::config::global_draw_distance() == 2.25,
            "showing an unnamed value overwrote it");
    enhancements.set_option_value("track_detail", uint32_t(1));
    enhancements.set_option_value("draw_distance", uint32_t(1));
    require(!lambo::config::no_lod_circuit(4) && lambo::config::global_draw_distance() == 1.5,
            "a named choice did not replace an unnamed value");
    std::cout << "PASS launch-time overrides, unrelated Apply, unnamed values and layout validation\n";
}

extern "C" void lambo_camera_control_tick(uint8_t*);
extern "C" int lambo_camera_control_view(uint8_t*, int, int);
extern "C" float lambo_camera_control_orbit(uint8_t*, int, int);

int main(int argc, char** argv) {
    try {
        require(argc == 2 || (argc == 3 && (std::string(argv[2]) == "--benchmark" || std::string(argv[2]) == "--launch-values")),
                "pass an isolated test directory, optionally followed by --benchmark or --launch-values");
        const std::filesystem::path path = argv[1];
        if (argc == 3 && std::string(argv[2]) == "--launch-values") {
            check_launch_values(path);
            return 0;
        }
        std::filesystem::create_directories(path);
        lambo::paths::set_executable_dir(path);
        lambo::paths::set_portable_forced(true);
        recomp::register_config_path(path);
        // CTest reuses this directory. Seed identities explicitly so a prior
        // run's intentionally remapped startup controller cannot affect this run.
        { std::ofstream file(path / "controls-framework.json");
          file << R"({"version":3,"profiles":[],"controllers":[]})"; }
        std::filesystem::remove(path / "driving-controls.json");
        // The steering save below leaves a .bak with the assists on; the loader
        // would fall back to it on the next run, so remove it too.
        std::filesystem::remove(path / "driving-controls.json.bak");
        // Likewise for the General page: a saved rumble_strength would make the
        // staged rumble edit below a no-op. The .bak goes too, because the
        // config loader falls back to it when the main file is missing.
        std::filesystem::remove(path / "general.json");
        std::filesystem::remove(path / "general.json.bak");
        // The frontend debugger is turned on by hand-editing this file, so the
        // General page must load that flag from disk. Only debug_mode is set;
        // the keys the file leaves out keep their registered defaults, so the
        // staged rumble edit below is still a real change.
        { std::ofstream file(path / "general.json"); file << R"({"debug_mode":true})"; }
        // Pedal settings used to live in pedals.json. A saved file must survive
        // the merge into the Driving page, so seed the legacy shape here.
        { std::ofstream file(path / "pedals.json");
          file << R"({"throttle_mode":"Analog","throttle_axis":"RT","throttle_negative":true,"throttle_deadzone":0.1,"throttle_saturation":0.9,"brake_mode":"Digital","brake_axis":"LT","brake_deadzone":0.2,"brake_saturation":0.85})"; }
        const nlohmann::json initial = {
            {"res_option", "Original2x"}, {"ds_option", 3}, {"msaa_option", "MSAA8X"},
            {"window_width", 1920}, {"window_height", 1080},
            {"texture_pack", "seed-pack"}, {"texture_dump", "seed-dump"},
            {"camera_distance_scale", .65}, {"future_option", "preserve me"},
            {"no_lod_circuit", {true, false, true, false, true, false}}};
        { std::ofstream file(path / "graphics.json"); file << initial; }
        lambo::config::load_and_apply_graphics();
        set_environment("LAMBO_PLAYER_CONFIG", (path / "player.json").string());
        require(lambo::player::set_saved_name("RACER"), "driver cache fixture");
        lambo::ui::create_frontend_settings([] { recompui::config::create_mods_tab(); });
        require(static_cast<bool>(recompui::config::get_text_entry("general", "name")),
                "Player Name has no controller text entry, so a PS5 cannot type it");
        lambo::ui::configure_frontend_input_defaults();
        // The option is registered default-off, so a normal build never turns
        // the debugger on. The file above is not read until finalize() below.
        require(!recompui::config::general::get_debug_mode_enabled(),
                "the frontend debugger option must default off");
        recompui::config::finalize();
        if (argc == 3) {
            benchmark_hidden_settings();
            return 0;
        }
        // The hand-edited flag is what the frontend reads at startup to decide
        // whether to initialise the RmlUi debugger.
        require(recompui::config::general::get_debug_mode_enabled(),
                "general.json did not enable the frontend debugger");
        require(lambo::ui::refresh_frontend_settings(true), "opening settings skipped refresh");
        require(!lambo::ui::refresh_frontend_settings(), "clean settings did not short-circuit");
        require(lambo::ui::refresh_frontend_settings(true), "queued page change skipped refresh");
        require(!lambo::ui::refresh_frontend_settings(), "forced refresh did not settle");
        recompinput::prompts::notify_bindings_changed();
        require(lambo::ui::refresh_frontend_settings(), "prompt revision change skipped settings refresh");
        require(!lambo::ui::refresh_frontend_settings(), "prompt refresh did not settle");
        lambo::config::set_window_size({1920, 1080});
        require(lambo::ui::refresh_frontend_settings(), "external window resize missed revision");
        auto& window_graphics = recompui::config::get_graphics_config();
        require(std::get<uint32_t>(window_graphics.get_option_value("window_size")) ==
                    window_size_choice(window_graphics, "1920x1080"), "window-only change stayed stale");
        window_graphics.set_option_value("rr_manual_value", 99.0);
        require(lambo::ui::refresh_frontend_settings(), "pending number edit skipped refresh");
        lambo::config::set_window_size({1280, 720});
        require(lambo::ui::refresh_frontend_settings(), "dirty page skipped external change");
        window_graphics.revert_temp_config();
        require(lambo::ui::refresh_frontend_settings(), "discard missed deferred external change");
        require(std::get<uint32_t>(window_graphics.get_option_value("window_size")) ==
                    window_size_choice(window_graphics, "1280x720"), "discard left stale window size");
        require(!lambo::ui::refresh_frontend_settings(), "discard did not settle");
        lambo::config::set_window_size({1920, 1080});
        lambo::ui::refresh_frontend_settings();
        auto& cheats = recompui::config::get_config("cheats");
        require(!cheats.requires_confirmation && cheats.external_storage, "cheats must be live and session-only");
        for (const auto& entry : lambo::cheats::catalog) {
            require(!std::get<bool>(cheats.get_option_value(entry.id)), "cheat defaults on");
            cheats.set_option_value(entry.id, true);
            require(lambo::cheats::enabled(entry.cheat), "cheat enable requires Apply");
            cheats.set_option_value(entry.id, false);
            require(!lambo::cheats::enabled(entry.cheat), "cheat disable requires Apply");
            lambo::cheats::set_enabled(entry.cheat, true);
            lambo::ui::refresh_frontend_settings();
            require(std::get<bool>(cheats.get_option_value(entry.id)), "cheat UI refresh failed");
            cheats.set_option_value(entry.id, false);
        }
        require(cheats.save_config() && !std::filesystem::exists(path / "cheats.json"),
                "session cheats were persisted");
        auto& driving = recompui::config::get_config("driving-controls");
        require(!std::get<bool>(driving.get_option_value("gyro")) &&
                !std::get<bool>(driving.get_option_value("auto_accelerate")), "driving assists must default off");
        driving.set_option_value("gyro", true);
        require(!std::get<bool>(driving.get_option_value("gyro")), "unapplied gyro change escaped");
        driving.revert_temp_config();
        require(!std::get<bool>(driving.get_temp_option_value("gyro")), "gyro discard failed");
        driving.set_option_value("gyro", true);
        driving.set_option_value("auto_accelerate", true);
        driving.set_option_value("gyro_range", 45.0);
        require(driving.save_config(), "driving settings save failed");
        driving.update_option_value("gyro", false);
        driving.apply_option_value("gyro");
        require(driving.load_config(), "driving settings reload failed");
        require(std::get<bool>(driving.get_option_value("gyro")) &&
                std::get<bool>(driving.get_option_value("auto_accelerate")) &&
                std::get<double>(driving.get_option_value("gyro_range")) == 45.0,
                "driving options did not persist");
        // Camera controls: on by default, and a saved change reaches the game thread.
        driving.set_option_value("camera_view_button", false);
        driving.set_option_value("camera_return", false);
        driving.set_option_value("camera_invert_y", true);
        driving.set_option_value("camera_sensitivity", 1.5);
        driving.set_option_value("camera_deadzone", 0.4);
        require(lambo::camera::settings().stick && lambo::camera::settings().view_button, "unapplied camera change escaped");
        require(driving.save_config() && driving.load_config(), "camera settings save failed");
        {
            const auto camera = lambo::camera::settings();
            require(camera.stick && !camera.view_button && !camera.recentre && camera.invert_y && !camera.invert_x &&
                    camera.sensitivity == 1.5f && camera.deadzone == 0.4f, "camera options did not persist or reach the game thread");
        }
        lambo::camera::publish_settings({});
        // Steering response: stock defaults, then a saved change reaches the game thread.
        require(!std::get<bool>(driving.get_option_value("steering_direct")) &&
                std::get<double>(driving.get_option_value("steering_game_deadzone")) == 4.0 &&
                std::get<double>(driving.get_option_value("steering_sensitivity")) == 1.0 &&
                std::get<double>(driving.get_option_value("steering_exponent")) == 1.0 &&
                !std::get<bool>(driving.get_option_value("steering_smoothing")) &&
                std::get<double>(driving.get_option_value("steering_smoothing_attack")) == 8.0 &&
                std::get<double>(driving.get_option_value("steering_smoothing_release")) == 16.0 &&
                lambo::steering::current() == lambo::steering::Settings{},
                "steering options must default to the original game");
        driving.set_option_value("steering_direct", true);
        driving.set_option_value("steering_game_deadzone", 2.0);
        driving.set_option_value("steering_sensitivity", 0.65);
        driving.set_option_value("steering_exponent", 2.0);
        driving.set_option_value("steering_smoothing", true);
        driving.set_option_value("steering_smoothing_attack", 5.0);
        driving.set_option_value("steering_smoothing_release", 20.0);
        require(driving.save_config(), "steering settings save failed");
        driving.update_option_value("steering_direct", false);
        driving.apply_option_value("steering_direct");
        require(driving.load_config(), "steering settings reload failed");
        {
            const auto steering = lambo::steering::current();
            require(std::get<bool>(driving.get_option_value("steering_direct")) &&
                    std::get<double>(driving.get_option_value("steering_game_deadzone")) == 2.0 &&
                    std::get<double>(driving.get_option_value("steering_sensitivity")) == 0.65 &&
                    std::get<double>(driving.get_option_value("steering_exponent")) == 2.0 &&
                    std::get<bool>(driving.get_option_value("steering_smoothing")) &&
                    std::get<double>(driving.get_option_value("steering_smoothing_attack")) == 5.0 &&
                    std::get<double>(driving.get_option_value("steering_smoothing_release")) == 20.0 &&
                    steering.direct && steering.native_deadzone == 2 &&
                    steering.sensitivity == 0.65 && steering.response_exponent == 2.0 &&
                    steering.smoothing && steering.smoothing_attack == 5 &&
                    steering.smoothing_release == 20,
                    "steering options did not persist and publish");
        }
        // The legacy pedals.json fixture above must have seeded the pedal options
        // now living on the merged Driving page.
        require(std::get<uint32_t>(driving.get_option_value("throttle_mode")) == 1 &&
                std::get<uint32_t>(driving.get_option_value("throttle_axis")) == 6 &&
                std::get<bool>(driving.get_option_value("throttle_negative")) &&
                std::get<double>(driving.get_option_value("throttle_deadzone")) == 0.1 &&
                std::get<double>(driving.get_option_value("throttle_saturation")) == 0.9 &&
                std::get<uint32_t>(driving.get_option_value("brake_mode")) == 0 &&
                std::get<uint32_t>(driving.get_option_value("brake_axis")) == 5 &&
                std::get<double>(driving.get_option_value("brake_deadzone")) == 0.2 &&
                std::get<double>(driving.get_option_value("brake_saturation")) == 0.85,
                "legacy pedals.json did not seed the merged Driving page");
        // Precedence: a pedal value the merged page has stored must win over a
        // stale pedals.json when the page reloads.
        { std::ofstream file(path / "driving-controls.json"); file << R"({"throttle_deadzone":0.33})"; }
        { std::ofstream file(path / "pedals.json"); file << R"({"throttle_deadzone":0.99})"; }
        require(driving.load_config(), "driving precedence reload failed");
        require(std::get<double>(driving.get_option_value("throttle_deadzone")) == 0.33,
                "a stale pedals.json overrode a saved driving-controls.json value");

        // The SDL pump posts the toggle and the presentation callback
        // publishes the applied context state. Verify both edges of that
        // contract without requiring a renderer in this settings test.
        lambo::ui::OverlayCaptureGate overlay;
        overlay.request(lambo::ui::Page::Settings);
        require(overlay.captures_input(), "opening settings did not capture input");
        const auto open_request = overlay.take_request();
        require(open_request.kind == lambo::ui::OverlayRequestKind::Page &&
                    open_request.page == lambo::ui::Page::Settings,
                "settings open request was not consumed");
        overlay.publish_context_capture(true);
        overlay.request_close();
        require(overlay.captures_input(), "close released input before render applied it");
        require(overlay.take_request().kind == lambo::ui::OverlayRequestKind::Close,
                "settings close request was not consumed");
        overlay.publish_context_capture(false);
        require(!overlay.captures_input(), "closing settings did not release input capture");

        auto& graphics = recompui::config::get_graphics_config();
        using namespace ultramodern::renderer;
        require(std::get<uint32_t>(graphics.get_option_value("res_option")) == uint32_t(Resolution::Original2x), "resolution import");
        require(std::get<uint32_t>(graphics.get_option_value("ds_option")) == 3, "3x supersampling import");
        require(std::get<uint32_t>(graphics.get_option_value("msaa_option")) == uint32_t(Antialiasing::MSAA8X), "8x MSAA import");
        // The window size is imported from graphics.json into the port snapshot,
        // and the picker seeds to the matching preset (the fixture is 1920x1080).
        require(lambo::config::window_size().width == 1920 && lambo::config::window_size().height == 1080, "window size import");
        require(std::get<uint32_t>(graphics.get_option_value("window_size")) == window_size_choice(graphics, "1920x1080"),
                "window picker did not seed from the imported size");
        // Mods owns texture packs, so Graphics must not present a second
        // selector. The legacy graphics.json key is still read, which is what
        // keeps a pack configured before the Mods route from being lost.
        require(!graphics.has_option("texture_pack"), "graphics must not offer a texture-pack selector");
        require(lambo::config::texture_pack_path() == "seed-pack", "legacy texture pack import");
        require(std::get<std::string>(graphics.get_option_value("texture_dump")) == "seed-dump", "texture dump import");
        // The player name and the startup launcher preference live on General,
        // which is confirmation-backed so the name can be staged instead of
        // written to player.json on every keystroke.
        auto& general = recompui::config::get_general_config();
        require(general.requires_confirmation, "General must stage the Player Name edit");
        require(general.has_option("name") && general.has_option("show_launcher") &&
                general.has_option("skip_copyright_screen"),
                "Player Name, launcher preference and copyright skip must be on General");
        const auto& general_schema = general.get_config_schema();
        const auto& name_option = general_schema.options.at(general_schema.options_by_id.at("name"));
        require(name_option.name == "Player Name", "the General name option label must be Player Name");
        // Narrow the check: several unrelated config errors also throw
        // std::runtime_error, and one of those must not read as "page removed".
        std::string missing_page;
        try { recompui::config::get_config("driver"); }
        catch (const std::exception& e) { missing_page = e.what(); }
        require(missing_page.find("driver") != std::string::npos,
                "the standalone Driver page still exists");
        std::string missing_pedals;
        try { recompui::config::get_config("pedals"); }
        catch (const std::exception& e) { missing_pedals = e.what(); }
        require(missing_pedals.find("pedals") != std::string::npos,
                "the standalone Pedals page still exists");
        general.set_option_value("name", std::string{});
        lambo::ui::refresh_frontend_settings();
        require(std::get<std::string>(general.get_temp_option_value("name")).empty(),
                "General refresh clobbered an active name edit");
        general.revert_temp_config();
        lambo::ui::refresh_frontend_settings();
        require(std::get<std::string>(general.get_option_value("name")) == "RACER",
                "General refresh missed an external name save");
        // An unapplied name edit must not reach player.json; Apply publishes it.
        general.set_option_value("name", std::string("CHAMPS"));
        require(lambo::player::saved_name() == "RACER", "unapplied name edit reached player.json");
        general.save_config();
        require(lambo::player::saved_name() == "CHAMPS", "applied name edit did not reach player.json");
        for (const std::string invalid : {std::string{}, std::string("123"), std::string("ABCDEFGHIJKLM"), std::string("Caf\xC3\xA9")}) {
            general.set_option_value("name", invalid);
            require(!general.can_save(), "invalid player name did not disable saving");
            require(general.get_option("name").description.find("Numbers, accents and symbols") != std::string::npos,
                    "invalid player name did not explain the allowed characters");
            require(!general.save_config(), "invalid player name committed");
            require(general.take_save_rejection_option() == std::optional<std::string>{"name"},
                    "invalid player name did not name the field needing correction");
            require(lambo::player::saved_name() == "CHAMPS" &&
                    std::get<std::string>(general.get_temp_option_value("name")) == invalid &&
                    general.is_dirty(),
                    "invalid player name did not preserve the typed edit");
        }
        general.set_option_value("name", std::string("  speed  racer  "));
        require(general.can_save(), "valid player name stayed unsaveable");
        require(general.get_option("name").description.find("Numbers, accents and symbols") == std::string::npos,
                "valid player name kept the validation error");
        require(general.save_config(), "valid normalized player name did not save");
        require(lambo::player::saved_name() == "SPEED RACER" &&
                std::get<std::string>(general.get_temp_option_value("name")) == "SPEED RACER",
                "successful player name save did not show the normalized name");
        general.set_option_value("name", std::string("WRITER"));
        const std::string blocked_player_config = (path / "graphics.json" / "player.json").string();
        const std::string player_config = (path / "player.json").string();
        set_environment("LAMBO_PLAYER_CONFIG", blocked_player_config);
        require(!general.save_config(), "player name write failure committed");
        require(general.take_save_rejection_option() == std::optional<std::string>{"name"},
                "player name write failure did not name the field needing correction");
        require(lambo::player::saved_name() == "SPEED RACER" &&
                std::get<std::string>(general.get_temp_option_value("name")) == "WRITER" &&
                general.is_dirty(),
                "player name write failure did not preserve the typed edit");
        require(general.get_option("name").description.find("could not be written") != std::string::npos &&
                general.get_option("name").description.find("Numbers, accents and symbols") == std::string::npos,
                "player name write failure did not distinguish itself from invalid input");
        set_environment("LAMBO_PLAYER_CONFIG", player_config);
        require(general.save_config() && lambo::player::saved_name() == "WRITER",
                "player name retry after restoring storage failed");
        require(general.get_option("name").description.find("could not be written") == std::string::npos,
                "successful player name retry kept the write error");
        // An empty name that was never edited is the factory state, not a
        // validation failure blocking unrelated General settings.
        lambo::player::clear_saved_name();
        lambo::ui::refresh_frontend_settings();
        require(std::get<std::string>(general.get_option_value("name")).empty() &&
                std::get<std::string>(general.get_temp_option_value("name")).empty() &&
                general.get_option("name").description.find("Numbers, accents and symbols") == std::string::npos,
                "clearing the player file did not restore the empty factory name");
        // A pending rumble edit must not stop an external name save appearing.
        general.set_option_value("rumble_strength", 60.0);
        require(general.is_dirty() && general.can_save(), "unchanged empty player name blocked a rumble edit");
        lambo::player::set_saved_name("CHAMPER");
        lambo::ui::refresh_frontend_settings();
        require(std::get<std::string>(general.get_temp_option_value("name")) == "CHAMPER",
                "an unrelated pending edit froze the name field");
        // The framework's own General options are staged on the same footer.
        general.save_config();
        { std::ifstream file(path / "general.json"); nlohmann::json saved_general; file >> saved_general;
          require(saved_general.at("rumble_strength") == 60, "staged General option did not reach general.json");
          // A General save must not drop the hand-edited flag, or the debugger
          // would switch itself off the next time the player changes a setting.
          require(saved_general.value("debug_mode", false), "the debugger flag did not survive a General save"); }
        general.revert_temp_config();
        general.set_option_value("show_launcher", true);
        general.save_config();
        require(lambo::config::show_launcher(), "launcher preference did not apply");
        require(general.get_option("button_icons").name == "Button icons",
                "Button icons setting is missing");
        general.set_option_value("button_icons", uint32_t(1));
        require(recompinput::prompts::icon_style() == recompinput::prompts::ButtonIconStyle::Automatic,
                "unapplied Button icons change escaped");
        require(general.save_config() &&
                recompinput::prompts::icon_style() == recompinput::prompts::ButtonIconStyle::Xbox,
                "Button icons choice did not apply");
        general.set_option_value("button_icons", uint32_t(0));
        require(general.save_config() &&
                recompinput::prompts::icon_style() == recompinput::prompts::ButtonIconStyle::Automatic,
                "Button icons did not return to Automatic");
        lambo::config::flush_pending_graphics_updates();
        { std::ifstream file(path / "graphics.json"); nlohmann::json launcher; file >> launcher;
          require(launcher.at("show_launcher") == true, "launcher preference did not persist"); }
        general.set_option_value("show_launcher", false);
        general.save_config();
        require(!lambo::config::show_launcher(), "launcher preference did not turn back off");
        require(!std::get<bool>(general.get_option_value("skip_copyright_screen")),
                "skip copyright screen must default off");
        general.set_option_value("skip_copyright_screen", true);
        require(!lambo::config::skip_copyright_screen(), "unapplied skip copyright screen edit escaped");
        require(general.save_config() && lambo::config::skip_copyright_screen(),
                "skip copyright screen did not apply");
        lambo::config::flush_pending_graphics_updates();
        { std::ifstream file(path / "graphics.json"); nlohmann::json saved; file >> saved;
          require(saved.at("skip_copyright_screen") == true, "skip copyright screen did not persist"); }
        lambo::config::set_skip_copyright_screen(false);
        lambo::ui::refresh_frontend_settings();
        require(!std::get<bool>(general.get_option_value("skip_copyright_screen")),
                "skip copyright screen option must refresh from port config");
        // Neither developer_mode nor texture_pack belongs here: the Debug tab is
        // the single visible owner of the former (issue #244), and the Mods tab
        // owns texture packs (issue #245), so Graphics drops it entirely.
        for (const char* key : {"api_option", "hpfb_option", "window_size", "texture_dump"})
            require(graphics.has_option(key) && !graphics.is_config_option_hidden(graphics.get_config_schema().options_by_id.at(key)), "missing primary graphics option");
        // The separate width/height sliders are replaced by the window-size picker.
        require(!graphics.has_option("window_width") && !graphics.has_option("window_height"),
                "the separate window width/height sliders still exist");
        // A picked size resizes the window without a restart (the main-thread pump
        // pushes it onto SDL), so the label must not claim otherwise. Guarded by
        // name because the claim is what the player reads.
        const auto& window_size_option = graphics.get_config_schema().options.at(
            graphics.get_config_schema().options_by_id.at("window_size"));
        require(window_size_option.name == "Window size",
                "the window-size label still claims a restart is needed");
        // The framework still defines developer_mode on the Graphics page; the
        // Debug tab is its single visible owner (issue #244).
        require(graphics.has_option("developer_mode") && graphics.is_config_option_hidden(graphics.get_config_schema().options_by_id.at("developer_mode")),
                "developer mode still offered under graphics");
        auto& debug = recompui::config::get_config("debug");
        require(debug.has_option("developer_mode") && !debug.is_config_option_hidden(debug.get_config_schema().options_by_id.at("developer_mode")),
                "missing developer mode on the debug tab");
        require(!std::filesystem::exists(path / "debug.json"), "duplicate debug owner");
        graphics.set_option_value("ds_option", uint32_t(2));
        require(lambo::config::current_graphics().ds_option == 3, "unapplied edit escaped");
        graphics.revert_temp_config();
        require(std::get<uint32_t>(graphics.get_temp_option_value("ds_option")) == 3, "discard failed");
        // HDR is off by default, and its tuning appears with the staged switch.
        const auto graphics_hidden = [&](const char* key) {
            return graphics.is_config_option_hidden(graphics.get_config_schema().options_by_id.at(key));
        };
        require(!std::get<bool>(graphics.get_option_value("hdr")) && !graphics_hidden("hdr"), "HDR switch missing or on by default");
        for (const char* key : {"hdr_highlights", "hdr_paper_white", "hdr_peak_brightness"})
            require(graphics_hidden(key), "HDR tuning is shown while HDR is off");
        graphics.set_option_value("hdr", true);
        for (const char* key : {"hdr_highlights", "hdr_paper_white", "hdr_peak_brightness"})
            require(!graphics_hidden(key), "HDR tuning is hidden while HDR is on");
        require(!lambo::config::hdr(), "unapplied HDR switch escaped");
        graphics.set_option_value("post_bloom", uint32_t(2));
        graphics.set_option_value("post_tonemap", uint32_t(1));
        graphics.set_option_value("post_motion_blur", 60.0);
        graphics.set_option_value("post_vignette", true);
        graphics.set_option_value("car_reflections", uint32_t(2));
        require(lambo::config::choice(lambo::config::Choice::Bloom) == 0, "unapplied glow escaped");
        graphics.set_option_value("hdr_highlights", 75.0);
        graphics.set_option_value("hdr_paper_white", 250.0);
        graphics.set_option_value("hdr_peak_brightness", uint32_t(1000));
        graphics.set_option_value("ds_option", uint32_t(4));
        graphics.save_config();
        require(lambo::config::current_graphics().ds_option == 4, "apply failed");
        require(lambo::config::hdr() && lambo::config::hdr_highlights() == 0.75 &&
                lambo::config::hdr_paper_white() == 250 && lambo::config::hdr_peak_brightness() == 1000, "HDR apply failed");
        require(lambo::config::choice(lambo::config::Choice::Bloom) == 2 && lambo::config::choice(lambo::config::Choice::ToneMap) == 1 &&
                lambo::config::post_motion_blur() == 0.6 && lambo::config::post_vignette() &&
                lambo::config::choice(lambo::config::Choice::CarReflections) == 2, "post-processing apply failed");
        // Picking a preset stages the choice and resolves it at Apply.
        graphics.set_option_value("window_size", window_size_choice(graphics, "2560x1440"));
        graphics.set_option_value("texture_dump", std::string("applied-dump"));
        graphics.save_config();
        lambo::config::flush_pending_graphics_updates();
        require(lambo::config::window_size().width == 2560 && lambo::config::window_size().height == 1440,
                "window size preset did not apply");
        require(std::get<uint32_t>(graphics.get_option_value("window_size")) == window_size_choice(graphics, "2560x1440"),
                "window picker did not reseed after Apply");
        require(lambo::config::texture_dump_dir() == "applied-dump", "texture dump option did not apply");
        // Discarding a staged pick leaves the saved size untouched.
        graphics.set_option_value("window_size", window_size_choice(graphics, "1280x720"));
        require(graphics.is_dirty(), "window pick did not stage");
        graphics.revert_temp_config();
        require(lambo::config::window_size().width == 2560 && lambo::config::window_size().height == 1440,
                "discarded window pick changed the saved size");
        // get_temp_option_value, not get_option_value: a staged pick lives in
        // temp_storage and never touches the permanent value, so the latter
        // would pass here whether or not the revert did anything. The UI radio
        // reads the temp value too.
        require(std::get<uint32_t>(graphics.get_temp_option_value("window_size")) == window_size_choice(graphics, "2560x1440"),
                "discarded window pick was not reverted in the UI");
        // Custom is a no-op over a preset, so it must not be selectable there.
        require(graphics.get_enum_option_disabled(graphics.get_config_schema().options_by_id.at("window_size"),
                    window_size_index(graphics, "Custom")),
                "Custom must be disabled while a preset is the live size");
        // Every advertised preset must resolve to the size it names and stay a
        // common desktop ratio. Walking the registered options keeps this from
        // restating the port's table, so a mis-paired entry cannot ship.
        size_t presets_checked = 0;
        for (const auto& entry : window_size_choices(graphics)) {
            if (entry.key == "Custom") continue;
            ++presets_checked;
            const size_t x = entry.key.find('x');
            const long long width = std::stoll(entry.key.substr(0, x));
            const long long height = std::stoll(entry.key.substr(x + 1));
            require(width * 9 == height * 16 || width * 10 == height * 16 || width * 3 == height * 4,
                    ("window size preset is not a common desktop ratio: " + entry.key).c_str());
            graphics.set_option_value("window_size", entry.value);
            graphics.save_config();
            lambo::config::flush_pending_graphics_updates();
            require(lambo::config::window_size().width == width && lambo::config::window_size().height == height,
                    ("window size preset did not resolve to its advertised size: " + entry.key).c_str());
        }
        require(presets_checked >= 11, "the picker lost most of its presets");
        // A size that is not a preset shows as Custom and survives saving an
        // unrelated Graphics option: Custom keeps the live size.
        lambo::config::set_window_size({1366, 768});
        lambo::config::flush_pending_graphics_updates();
        require(graphics.load_config(), "graphics reload failed");
        require(std::get<uint32_t>(graphics.get_option_value("window_size")) == window_size_choice(graphics, "Custom"),
                "a non-preset window size did not show as Custom");
        // A custom size is the only case where Custom is meaningful, so it has
        // to be selectable again.
        require(!graphics.get_enum_option_disabled(graphics.get_config_schema().options_by_id.at("window_size"),
                    window_size_index(graphics, "Custom")),
                "Custom must stay enabled when the live size is not a preset");
        graphics.set_option_value("ds_option", uint32_t(2));
        graphics.save_config();
        lambo::config::flush_pending_graphics_updates();
        require(lambo::config::window_size().width == 1366 && lambo::config::window_size().height == 768,
                "an unrelated Graphics save overwrote a custom window size");
        // Applying Graphics must leave the compatibility key exactly as it was, so
        // the pack a player set up earlier still loads. Clearing it is a separate,
        // explicit write -- that is the documented migration to Mods-only.
        nlohmann::json after_graphics_save;
        { std::ifstream file(path / "graphics.json"); file >> after_graphics_save; }
        require(after_graphics_save.at("texture_pack") == "seed-pack",
                "graphics save dropped the legacy texture_pack key");
        require(lambo::config::texture_pack_path() == "seed-pack",
                "graphics save cleared the legacy texture pack");
        lambo::config::set_texture_pack_path("");
        lambo::config::flush_pending_graphics_updates();
        require(lambo::config::texture_pack_path().empty(), "legacy texture pack did not clear");
        nlohmann::json after_migration;
        { std::ifstream file(path / "graphics.json"); file >> after_migration; }
        require(after_migration.at("texture_pack") == "", "cleared texture_pack key was not persisted");
        lambo::config::set_texture_pack_path("seed-pack");
        lambo::config::flush_pending_graphics_updates();
        require(lambo::config::texture_pack_path() == "seed-pack", "texture pack fixture restore failed");
        lambo::config::update_saved_window_mode(WindowMode::Fullscreen);
        lambo::ui::refresh_frontend_settings();
        require(std::get<uint32_t>(graphics.get_option_value("wm_option")) == uint32_t(WindowMode::Fullscreen), "external fullscreen refresh");
        graphics.set_option_value("ds_option", uint32_t(3));
        lambo::config::update_saved_window_mode(WindowMode::Windowed);
        lambo::ui::refresh_frontend_settings();
        require(std::get<uint32_t>(graphics.get_temp_option_value("ds_option")) == 3, "refresh discarded pending edit");
        graphics.save_config();
        require(lambo::config::current_graphics().wm_option == WindowMode::Windowed, "apply undid external fullscreen toggle");
        // Developer Mode lives on the Debug tab, but keeps its graphics.json key
        // and its restart-only runtime behaviour.
        require(!lambo::config::developer_mode(), "developer mode defaults off");
        debug.set_option_value("developer_mode", true);
        require(lambo::config::developer_mode(), "developer mode live update");
        graphics.set_option_value("ds_option", uint32_t(4));
        graphics.save_config();
        // A Graphics Apply starts from the port snapshot, so it must carry the
        // Debug tab's value through instead of writing the seeded one back.
        require(lambo::config::developer_mode(), "graphics apply reverted the debug tab value");
        auto& enhancements = recompui::config::get_config("enhancements");
        require(enhancements.has_option("remove_blue_hud_bar"), "missing blue HUD bar option");
        require(!std::get<bool>(enhancements.get_option_value("remove_blue_hud_bar")),
                "blue HUD bar removal must default off");
        enhancements.set_option_value("remove_blue_hud_bar", true);
        require(lambo::config::remove_blue_hud_bar(), "blue HUD bar removal must apply immediately");
        lambo::config::set_remove_blue_hud_bar(false);
        lambo::ui::refresh_frontend_settings();
        require(!std::get<bool>(enhancements.get_option_value("remove_blue_hud_bar")),
                "blue HUD bar option must refresh from port config");
        enhancements.set_option_value("remove_blue_hud_bar", true);
        require(enhancements.has_option("race_cars"), "missing race field option");
        require(std::get<double>(enhancements.get_option_value("race_cars")) == 6, "default race field");
        enhancements.set_option_value("race_cars", 16.0);
        require(lambo::config::race_cars() == 16, "race field callback");
        lambo::config::set_race_cars(2);
        lambo::ui::refresh_frontend_settings();
        require(std::get<double>(enhancements.get_option_value("race_cars")) == 2, "race field refresh");
        enhancements.set_option_value("race_cars", 6.0);
        require(enhancements.has_option("car_select_info"), "missing car select info option");
        require(!std::get<bool>(enhancements.get_option_value("car_select_info")),
                "car select info must default off");
        enhancements.set_option_value("car_select_info", true);
        require(lambo::config::car_select_info(), "car select info must apply immediately");
        lambo::config::set_car_select_info(false);
        lambo::ui::refresh_frontend_settings();
        require(!std::get<bool>(enhancements.get_option_value("car_select_info")),
                "car select info option must refresh from port config");
        enhancements.set_option_value("car_select_info", true);
        require(!std::get<bool>(enhancements.get_option_value("tire_display")), "tire display must default off");
        enhancements.set_option_value("tire_display", true);
        require(lambo::config::tire_display(), "tire display must apply immediately");
        lambo::config::set_tire_display(false);
        lambo::ui::refresh_frontend_settings();
        require(!std::get<bool>(enhancements.get_option_value("tire_display")),
                "tire display option must refresh from port config");
        enhancements.set_option_value("tire_display", true);
        // Rumble and menu stick feel sit with the other controller options, so
        // they follow General's Apply/Discard. graphics.json still owns them.
        for (const char* key : {"slip_rumble", "menu_stick_sensitivity"}) {
            require(general.has_option(key), "missing controller option on General");
            require(!enhancements.has_option(key), "controller option is offered twice");
        }
        lambo::ui::refresh_frontend_settings(true);
        require(!std::get<bool>(general.get_option_value("slip_rumble")), "slip rumble must default off");
        general.set_option_value("slip_rumble", true);
        require(!lambo::config::slip_rumble(), "unapplied slip rumble edit escaped");
        lambo::ui::refresh_frontend_settings();
        require(std::get<bool>(general.get_temp_option_value("slip_rumble")), "refresh discarded a pending slip rumble edit");
        require(general.save_config() && lambo::config::slip_rumble(), "slip rumble did not apply");
        lambo::config::set_slip_rumble(false);
        lambo::ui::refresh_frontend_settings();
        require(!std::get<bool>(general.get_option_value("slip_rumble")),
                "slip rumble option must refresh from port config");
        general.set_option_value("slip_rumble", true);
        general.set_option_value("menu_stick_sensitivity", 180.0);
        require(general.save_config(), "controller options did not save");
        for (const char* key : {"automatic_pit_stops", "native_tick_rate", "physics_rate", "handling", "glancing_walls", "fog_match", "sky_match", "track_detail", "draw_distance", "fog_scale", "camera_distance", "camera_height", "camera_fov", "camera_dynamic_fov", "camera_chase_dynamics", "camera_shake_strength", "camera_extra_views", "rear_view_mirror"})
            require(enhancements.has_option(key), "missing enhancement");
        // One Track detail choice replaces the master switch and six circuit rows.
        // The fixture's circuit list matches no level, so it shows as Custom and
        // stays recoverable after trying the others.
        require(!enhancements.has_option("no_lod") && !enhancements.has_option("circuit_1"),
                "the per-circuit geometry rows are back");
        const auto option_index = [](const recomp::config::Config& page, const char* id) {
            return page.get_config_schema().options_by_id.at(id);
        };
        const auto enum_value = [&](const recomp::config::Config& page, const char* id, const std::string& key) {
            for (const auto& entry : page.get_option_config<recomp::config::ConfigOptionEnum>(option_index(page, id)).options)
                if (entry.key == key) return entry.value;
            throw std::runtime_error("missing choice " + key);
        };
        const auto circuits = [] {
            std::array<bool, 6> values{};
            for (int i = 0; i < 6; ++i) values[i] = lambo::config::no_lod_circuit(i);
            return values;
        };
        const std::array<bool, 6> custom_circuits{true, false, true, false, true, false};
        const auto shown_detail = [&] { return std::get<uint32_t>(enhancements.get_option_value("track_detail")); };
        require(shown_detail() == enum_value(enhancements, "track_detail", "Custom"), "a hand-edited circuit list must show as Custom");
        enhancements.set_option_value("track_detail", enum_value(enhancements, "track_detail", "Original"));
        require(!lambo::config::no_lod() && circuits() == custom_circuits, "Original detail must only turn the master switch off");
        require(enhancements.is_config_option_hidden(option_index(enhancements, "draw_distance")),
                "draw distance has no effect with Original detail and must be hidden");
        enhancements.set_option_value("track_detail", enum_value(enhancements, "track_detail", "Maximum"));
        require(lambo::config::no_lod() && circuits() == std::array<bool, 6>{true, true, true, true, true, true}, "Maximum detail");
        require(!enhancements.is_config_option_hidden(option_index(enhancements, "draw_distance")), "draw distance stayed hidden");
        enhancements.set_option_value("track_detail", enum_value(enhancements, "track_detail", "Enhanced"));
        require(lambo::config::no_lod() && circuits() == std::array<bool, 6>{true, true, true, false, false, false}, "Enhanced detail");
        enhancements.set_option_value("track_detail", enum_value(enhancements, "track_detail", "Custom"));
        require(lambo::config::no_lod() && circuits() == custom_circuits, "Custom detail did not restore the hand-edited list");
        lambo::config::set_no_lod(false);
        lambo::ui::refresh_frontend_settings();
        require(shown_detail() == enum_value(enhancements, "track_detail", "Original"), "track detail missed an external change");
        lambo::config::set_no_lod(true);
        lambo::ui::refresh_frontend_settings();
        // Named distances write the existing multiplier.
        for (const auto& [key, scale] : {std::pair<const char*, double>{"Original", 1.0}, {"VeryFar", 3.0}, {"Unlimited", 0.0}, {"Far", 1.5}}) {
            enhancements.set_option_value("draw_distance", enum_value(enhancements, "draw_distance", key));
            require(lambo::config::global_draw_distance() == scale, "draw distance choice wrote the wrong multiplier");
        }
        // Showing a value outside the named ones must not overwrite it.
        lambo::config::set_global_draw_distance(2.25);
        lambo::config::set_camera_height_scale(0.333);
        lambo::ui::refresh_frontend_settings();
        require(lambo::config::global_draw_distance() == 2.25 && lambo::config::camera_height_scale() == 0.333,
                "refreshing the menu rewrote a saved value");
        lambo::config::set_global_draw_distance(1.5);
        lambo::config::set_camera_height_scale(1.0);
        lambo::ui::refresh_frontend_settings();
        // Layouts only arrange rows, so check that nothing a player can change was
        // left out of one and that every row explains itself.
        for (const char* id : {"general", "graphics", "enhancements", "driving-controls", "debug", "cheats"}) {
            const auto& page = recompui::config::get_config(id);
            const auto& layout = recompui::config::get_tab_layout(id).sections;
            std::set<std::string> placed;
            for (const auto& section : layout) {
                require(!section.options.empty(), "empty settings section");
                for (const auto& entry : section.options) placed.insert(entry.id);
            }
            for (const auto& option : page.get_config_schema().options) {
                if (option.hidden) continue;
                require(!option.description.empty(), ("setting has no description: " + option.id).c_str());
                const bool retired = std::string(id) == "graphics" && option.id == "developer_mode";
                require(layout.empty() || retired || placed.contains(option.id),
                        ("setting is missing from its page layout: " + option.id).c_str());
            }
        }
        // Dependent rows appear only while the choice they refine is on.
        const auto hidden = [&](const recomp::config::Config& page, const char* id) { return page.is_config_option_hidden(option_index(page, id)); };
        driving.set_option_value("throttle_mode", uint32_t(0));
        require(hidden(driving, "throttle_axis") && hidden(driving, "throttle_saturation"), "button throttle still shows analog tuning");
        driving.set_option_value("throttle_mode", uint32_t(1));
        require(!hidden(driving, "throttle_axis") && !hidden(driving, "throttle_saturation"), "analog throttle hides its tuning");
        driving.revert_temp_config();
        require(hidden(debug, "rt_shadow_rays"), "shadow quality is shown while ray-traced shadows are off");
        // Ray-traced shadows are pre-alpha, so they live on the Debug tab and
        // must not appear in the player-facing Enhancements tab.
        for (const char* key : {"rt_shadows", "rt_shadow_rays", "rt_shadow_softness"}) {
            require(debug.has_option(key), "missing ray-traced shadow option on the debug tab");
            require(!enhancements.has_option(key), "ray-traced shadow option leaked into Enhancements");
        }
        require(!lambo::config::rt_shadows() && !std::get<bool>(debug.get_option_value("rt_shadows")),
                "ray-traced shadows must default to Original");
        // Admission accepts every player car, so the text must not narrow it.
        require(debug.get_option("rt_shadows").description.find("first car") == std::string::npos,
                "ray-traced shadow description understates the supported cars");
        // The pre-alpha wording is the reason the setting is off Enhancements.
        // Each row's description is shown on its own, so all three carry the
        // bug/lighting warning rather than relying on the toggle above them.
        require(debug.get_option("rt_shadows").name.find("pre-alpha") != std::string::npos,
                "ray-traced shadow toggle is not labelled pre-alpha");
        for (const char* key : {"rt_shadows", "rt_shadow_rays", "rt_shadow_softness"})
            require(debug.get_option(key).description.find("lighting issues") != std::string::npos,
                    "ray-traced shadow option does not warn about lighting issues");
        debug.set_option_value("rt_shadows", true);
        debug.set_option_value("rt_shadow_rays", uint32_t(16));
        debug.set_option_value("rt_shadow_softness", 1.25);
        require(lambo::config::rt_shadows() && lambo::config::rt_shadow_rays() == 16 &&
                lambo::config::rt_shadow_softness() == 1.25, "ray-traced shadow live update");
        require(!lambo::config::automatic_pit_stops(), "pit assistance defaults off");
        enhancements.set_option_value("automatic_pit_stops", true);
        require(lambo::config::automatic_pit_stops(), "pit assistance live update");
        require(lambo::config::arcade_time_bonus() == lambo::config::ArcadeTimeBonus::Hard &&
                lambo::config::arcade_checkpoint_bonus() == 0, "Arcade time bonus defaults to Hard");
        enhancements.set_option_value("arcade_time_bonus", uint32_t(lambo::config::ArcadeTimeBonus::Easy));
        require(lambo::config::arcade_time_bonus() == lambo::config::ArcadeTimeBonus::Easy &&
                lambo::config::arcade_checkpoint_bonus() == 4, "Arcade time bonus live update");
        require(lambo::config::native_tick_rate() == 30, "the game rate is not original by default");
        enhancements.set_option_value("native_tick_rate", enum_value(enhancements, "native_tick_rate", "60 Hz"));
        require(lambo::config::native_tick_rate() == 60, "the game rate applies live");
        require(lambo::config::physics_rate() == 30 && !lambo::config::glancing_walls() &&
                lambo::config::handling() == lambo::config::Handling::Original, "physics is not original by default");
        enhancements.set_option_value("physics_rate", uint32_t(60));
        enhancements.set_option_value("handling", uint32_t(lambo::config::Handling::Grip));
        enhancements.set_option_value("glancing_walls", true);
        require(lambo::config::physics_rate() == 60 && lambo::config::glancing_walls() &&
                lambo::config::handling() == lambo::config::Handling::Grip, "physics live update");
        enhancements.set_option_value("camera_distance", 80.0);
        require(lambo::config::camera_dynamic_fov() == 0 && !lambo::config::camera_chase_dynamics() &&
                lambo::config::camera_shake_strength() == 0 && !lambo::config::camera_extra_views(),
                "camera movement is off by default");
        enhancements.set_option_value("camera_dynamic_fov", 12.0);
        enhancements.set_option_value("camera_chase_dynamics", true);
        enhancements.set_option_value("camera_shake_strength", 50.0);
        enhancements.set_option_value("camera_extra_views", true);
        require(lambo::config::choice(lambo::config::Choice::RearViewMirror) == 0, "the mirror is off by default");
        enhancements.set_option_value("rear_view_mirror", enum_value(enhancements, "rear_view_mirror", "On"));
        require(lambo::config::choice(lambo::config::Choice::RearViewMirror) == 1, "the mirror applies live");
        require(lambo::config::choice(lambo::config::Choice::TimeTrialGhost) == 0, "no ghost by default");
        enhancements.set_option_value("time_trial_ghost", enum_value(enhancements, "time_trial_ghost", "Best lap"));
        require(lambo::config::choice(lambo::config::Choice::TimeTrialGhost) == 1, "the ghost applies live");
        require(lambo::config::choice(lambo::config::Choice::RaceReplay) == 0, "no replay by default");
        enhancements.set_option_value("race_replay", enum_value(enhancements, "race_replay", "On"));
        require(lambo::config::choice(lambo::config::Choice::RaceReplay) == 1, "the replay applies live");
        enhancements.set_option_value("ai_pace_mode", enum_value(enhancements, "ai_pace_mode", "Fair"));
        enhancements.set_option_value("ai_skill", 115.0);
        enhancements.set_option_value("slipstream", enum_value(enhancements, "slipstream", "On"));
        enhancements.set_option_value("grid_order", enum_value(enhancements, "grid_order", "Reverse"));
        require(lambo::config::choice(lambo::config::Choice::AiPaceMode) == 1 && lambo::config::number(lambo::config::Number::AiSkill) == 115 &&
                lambo::config::choice(lambo::config::Choice::Slipstream) == 1 && lambo::config::choice(lambo::config::Choice::GridOrder) == 2,
                "rivals apply live");
        require(lambo::config::camera_dynamic_fov() == 12 && lambo::config::camera_chase_dynamics() &&
                lambo::config::camera_shake_strength() == .5 && lambo::config::camera_extra_views(),
                "camera movement applies live");
        enhancements.set_option_value("track_detail", enum_value(enhancements, "track_detail", "Maximum"));
        require(lambo::config::camera_distance_scale() == .8, "camera update");
        require(lambo::config::no_lod_circuit(1), "track detail update");
        require(lambo::config::menu_stick_sensitivity() == 1.8, "menu stick sensitivity update");
        lambo::config::flush_pending_graphics_updates();
        nlohmann::json saved;
        { std::ifstream file(path / "graphics.json"); file >> saved; }
        require(saved.at("future_option") == "preserve me", "unknown settings lost");
        require(saved.at("automatic_pit_stops") == true, "pit assistance persistence");
        require(saved.at("arcade_time_bonus") == "easy", "Arcade time bonus persistence");
        require(saved.at("native_tick_rate") == 60 && saved.at("physics_rate") == 60 && saved.at("handling") == "grip" &&
                saved.at("glancing_walls") == true, "physics persistence");
        require(saved.at("camera_dynamic_fov") == 12.0 && saved.at("camera_chase_dynamics") == true &&
                saved.at("camera_shake_strength") == .5 && saved.at("camera_extra_views") == true, "camera movement persistence");
        require(saved.at("rear_view_mirror") == "On", "mirror persistence");
        require(saved.at("ai_pace_mode") == "Fair" && saved.at("ai_skill") == 115 && saved.at("slipstream") == "On" &&
                saved.at("grid_order") == "Reverse", "rivals persistence");
        require(saved.at("remove_blue_hud_bar") == true, "blue HUD bar removal persistence");
        require(saved.at("car_select_info") == true, "car select info persistence");
        require(saved.at("tire_display") == true, "tire display persistence");
        require(saved.at("slip_rumble") == true, "slip rumble persistence");
        require(saved.at("menu_stick_sensitivity") == 1.8, "menu stick sensitivity persistence");
        require(saved.at("rt_shadows") == true && saved.at("rt_shadow_rays") == 16 &&
                saved.at("rt_shadow_softness") == 1.25, "ray-traced shadow persistence");
        require(saved.at("ds_option") == 4, "graphics persistence");
        require(saved.at("hdr") == true && saved.at("hdr_highlights") == 0.75 && saved.at("hdr_paper_white") == 250.0 &&
                saved.at("hdr_peak_brightness") == 1000, "HDR persistence");
        require(saved.at("developer_mode") == true, "developer mode persistence");
        // The picker borrows the schema; the port keeps writing the existing
        // window_width/window_height format and must not leak the option id.
        require(saved.at("window_width") == 1366 && saved.at("window_height") == 768,
                "the picker stopped persisting the existing window_width/window_height format");
        require(!saved.contains("window_size"), "the picker leaked its own key into graphics.json");
        require(!std::filesystem::exists(path / "enhancements.json"), "duplicate enhancement owner");
        require(recompui::config::get_config("driving-controls").has_option("brake_saturation"), "brake calibration missing");
        using namespace recompinput;
        const int p1 = profiles::get_or_create_mp_keyboard_profile_index(0);
        const int p2 = profiles::get_or_create_mp_keyboard_profile_index(1);
        // New multiplayer keyboard profiles are blank; the port seeds only the
        // menu actions because SDL key events carry no keyboard identity.
        lambo::ui::ensure_keyboard_menu_bindings();
        require(profiles::get_input_binding(p1, GameInput::BACK_MENU, 0) == InputField::keyboard(SDL_SCANCODE_F2) &&
                profiles::get_input_binding(p1, GameInput::TAB_LEFT_MENU, 0) == InputField::keyboard(SDL_SCANCODE_F3) &&
                profiles::get_input_binding(p1, GameInput::TAB_RIGHT_MENU, 0) == InputField::keyboard(SDL_SCANCODE_F4),
            "keyboard menu defaults were not seeded");
        const auto translated_key = [](SDL_Scancode scancode, SDL_Keycode sym) {
            SDL_Event key{};
            key.type = SDL_KEYDOWN;
            key.key.keysym.scancode = scancode;
            key.key.keysym.sym = sym;
            lambo::ui::translate_keyboard_menu_event(key);
            return key;
        };
        require(translated_key(SDL_SCANCODE_F2, SDLK_F2).key.keysym.sym == SDLK_F15 &&
                translated_key(SDL_SCANCODE_F3, SDLK_F3).key.keysym.sym == SDLK_F16 &&
                translated_key(SDL_SCANCODE_F4, SDLK_F4).key.keysym.sym == SDLK_F17,
            "default keyboard tab/back bindings did not translate to menu actions");
        require(translated_key(SDL_SCANCODE_F2, SDLK_F2).key.keysym.scancode == SDL_SCANCODE_F2,
            "keyboard menu translation hid the physical scancode from binding scans");
        // Quick Race listens for the canonical Apply/Back action keys, so a
        // remapped keyboard key must translate to the same F/F15 the view takes.
        profiles::set_input_binding(p1, GameInput::APPLY_MENU, 0, InputField::keyboard(SDL_SCANCODE_G));
        profiles::set_input_binding(p1, GameInput::BACK_MENU, 0, InputField::keyboard(SDL_SCANCODE_H));
        require(translated_key(SDL_SCANCODE_G, SDLK_g).key.keysym.sym == SDLK_f &&
                translated_key(SDL_SCANCODE_H, SDLK_h).key.keysym.sym == SDLK_F15,
            "remapped Apply/Back keys did not reach Quick Race's action keys");
        profiles::set_input_binding(p1, GameInput::APPLY_MENU, 0, InputField::keyboard(SDL_SCANCODE_F));
        profiles::set_input_binding(p1, GameInput::BACK_MENU, 0, InputField::keyboard(SDL_SCANCODE_F2));
        // A custom Toggle key becomes the canonical Escape action; the then-unbound
        // physical Escape no longer bypasses the binding as a fixed menu key.
        profiles::clear_input_binding(p1, GameInput::TOGGLE_MENU);
        profiles::set_input_binding(p1, GameInput::TOGGLE_MENU, 0, InputField::keyboard(SDL_SCANCODE_F5));
        require(translated_key(SDL_SCANCODE_F5, SDLK_F5).key.keysym.sym == SDLK_ESCAPE,
            "custom keyboard Toggle binding did not translate");
        require(translated_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE).key.keysym.sym == SDLK_UNKNOWN,
            "unbound physical Escape bypassed the Toggle binding");
        profiles::clear_input_binding(p1, GameInput::TOGGLE_MENU);
        profiles::set_input_binding(p1, GameInput::TOGGLE_MENU, 0, InputField::keyboard(SDL_SCANCODE_ESCAPE));
        // Exact stock F15/F16/F17 bindings migrate; a deliberate custom binding
        // or individually cleared action is not overwritten.
        profiles::clear_input_binding(p1, GameInput::TAB_RIGHT_MENU);
        profiles::set_input_binding(p1, GameInput::TAB_RIGHT_MENU, 0, InputField::keyboard(SDL_SCANCODE_F17));
        lambo::ui::ensure_keyboard_menu_bindings();
        require(profiles::get_input_binding(p1, GameInput::TAB_RIGHT_MENU, 0) == InputField::keyboard(SDL_SCANCODE_F4),
            "stock F17 keyboard tab binding did not migrate");
        profiles::clear_input_binding(p1, GameInput::TAB_RIGHT_MENU);
        profiles::set_input_binding(p1, GameInput::TAB_RIGHT_MENU, 0, InputField::keyboard(SDL_SCANCODE_F6));
        lambo::ui::ensure_keyboard_menu_bindings();
        require(profiles::get_input_binding(p1, GameInput::TAB_RIGHT_MENU, 0) == InputField::keyboard(SDL_SCANCODE_F6),
            "custom keyboard tab binding was overwritten");
        profiles::clear_input_binding(p1, GameInput::TAB_RIGHT_MENU);
        lambo::ui::ensure_keyboard_menu_bindings();
        require(profiles::get_input_binding(p1, GameInput::TAB_RIGHT_MENU, 0).is_empty(),
            "individually cleared keyboard menu binding reappeared");
        profiles::set_input_binding(p1, GameInput::TAB_RIGHT_MENU, 0, InputField::keyboard(SDL_SCANCODE_F4));
        profiles::set_input_binding(p1, GameInput::A, 0, InputField::keyboard(SDL_SCANCODE_X));
        profiles::set_input_binding(p2, GameInput::A, 0, InputField::keyboard(SDL_SCANCODE_C));
        require(profiles::get_input_binding(p1, GameInput::A, 0).input_id != profiles::get_input_binding(p2, GameInput::A, 0).input_id, "players share mappings");
        require(profiles::save_controls_config(path / "controls-framework.json"), "profiles save failed");
        lambo::controls::ControlsConfig legacy;
        const std::string guid(32, '0');
        legacy.profiles[guid] = lambo::controls::default_profile();
        legacy.profiles[guid].digital[0] = {lambo::controls::ButtonSource{lambo::controls::LogicalButton::Y}};
        require(lambo::controls::save_config(legacy, path / "controls.json").saved, "legacy fixture save");
        lambo::ui::import_frontend_profiles();
        const int imported = profiles::get_input_profile_by_key("legacy-" + guid);
        require(imported >= 0, "legacy profile missing");
        require(profiles::get_input_binding(imported, GameInput::A, 0).input_id == SDL_CONTROLLER_BUTTON_Y, "legacy button import");
        require(profiles::get_input_binding(imported, GameInput::Y_AXIS_POS, 0).input_id == -(SDL_CONTROLLER_AXIS_LEFTY + 1), "legacy stick inversion");
        // The fixture must see only the virtual controllers it attaches. Keep
        // physical devices out of this process (issue #280): the backend hints
        // stop HIDAPI/RawInput/XInput/DirectInput, and the device filter drops
        // controllers from backends without such a hint (Windows.Gaming.Input
        // in the pinned SDL 2.26). Neither alone isolated an Xbox pad; virtual
        // devices still pass the filter. Override priority, so a developer's
        // environment cannot re-admit a pad. Only this test process sets them.
        for (const char* backend : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_RAWINPUT,
                                    SDL_HINT_XINPUT_ENABLED, SDL_HINT_DIRECTINPUT_ENABLED})
            SDL_SetHintWithPriority(backend, "0", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x0001/0x0001",
                                SDL_HINT_OVERRIDE);
        require(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0, "SDL input init");
        players::set_player_count_range(1, 4);
        players::set_single_player_mode(false);
        lambo::ui::initialize_frontend_controllers();
        require(players::get_player(0).keyboard_enabled, "no-controller keyboard fallback");
        SDL_VirtualJoystickDesc startup_desc{};
        startup_desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        startup_desc.type = SDL_JOYSTICK_TYPE_UNKNOWN;
        startup_desc.naxes = 6;
        startup_desc.nbuttons = 15;
        startup_desc.vendor_id = 1;
        startup_desc.product_id = 1;
        startup_desc.name = "Unmapped startup controller";
        const int startup_device = SDL_JoystickAttachVirtualEx(&startup_desc);
        require(startup_device >= 0, "startup controller attach");
        require(!SDL_IsGameController(startup_device), "startup controller already had a mapping");
        char startup_guid[33]{};
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(startup_device), startup_guid, sizeof(startup_guid));
        const auto executable_dir = path / "controller-db-executable";
        const auto profile_dir = path / "controller-db-profile";
        std::filesystem::create_directories(executable_dir);
        std::filesystem::create_directories(profile_dir);
        std::filesystem::remove(profile_dir / "gamecontrollerdb.txt");
        lambo::paths::set_executable_dir(executable_dir);
        lambo::paths::set_data_dir(profile_dir);
        const auto write_mapping = [&](const std::filesystem::path& directory, const char* binding,
                                       const std::string& platform) {
            std::ofstream file(directory / "gamecontrollerdb.txt");
            file << startup_guid << ",Unmapped startup controller,a:" << binding << ',' << platform << '\n';
            file.close();
            require(file.good(), "write startup controller database");
        };
        write_mapping(executable_dir, "b1", "");
        lambo::ui::load_controller_mappings();
        require(!SDL_IsGameController(startup_device), "SDL accepted an untagged file mapping");
        const std::string platform = std::string("platform:") + SDL_GetPlatform() + ',';
        write_mapping(executable_dir, "b1", platform);
        lambo::ui::load_controller_mappings();
        auto* mapped = SDL_GameControllerOpen(startup_device);
        require(mapped != nullptr, "executable controller database was not loaded");
        const auto binding = SDL_GameControllerGetBindForButton(mapped, SDL_CONTROLLER_BUTTON_A);
        require(binding.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && binding.value.button == 1,
            "executable controller mapping did not bind A to button 1");
        SDL_GameControllerClose(mapped);
        write_mapping(profile_dir, "b0", platform);
        lambo::ui::load_controller_mappings();
        lambo::paths::set_data_dir({});
        lambo::paths::set_executable_dir(path);
        std::filesystem::remove(profile_dir / "gamecontrollerdb.txt");
        std::filesystem::remove(executable_dir / "gamecontrollerdb.txt");
        std::filesystem::remove(profile_dir);
        std::filesystem::remove(executable_dir);
        // Device is present before host startup; deliberately discard added events.
        SDL_FlushEvents(SDL_CONTROLLERDEVICEADDED, SDL_CONTROLLERDEVICEADDED);
        lambo::ui::initialize_frontend_controllers();
        require(players::get_player(0).controller != nullptr, "pre-attached controller not assigned at startup");
        const auto startup_instance = SDL_JoystickGetDeviceInstanceID(startup_device);
        require(get_controller_from_joystick_id(startup_instance) == players::get_player(0).controller,
            "startup controller missing framework state");
        require(SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(players::get_player(0).controller), 0, 1) == 0,
            "press physical button 0 on startup controller");
        SDL_JoystickUpdate();
        poll_inputs();
        uint16_t startup_buttons = 0; float startup_x = 0, startup_y = 0;
        profiles::get_n64_input(0, &startup_buttons, &startup_x, &startup_y);
        require(startup_buttons & 0x8000, "profile directory mapping did not drive guest A from button 0");
        const auto live_guid = profiles::get_guid_from_sdl_controller(players::get_player(0).controller);
        const nlohmann::json saved_guid = live_guid;
        ControllerGUID restored_guid{};
        recompinput::from_json(saved_guid, restored_guid);
        require(restored_guid.hash == live_guid.hash, "saved controller identity loses lookup hash on reload");
        const int saved_profile = profiles::add_input_profile("startup-saved", "Startup saved", InputDevice::Controller, true);
        profiles::reset_profile_bindings(saved_profile, InputDevice::Controller);
        profiles::set_input_binding(saved_profile, GameInput::A, 0, InputField::controller_digital(SDL_CONTROLLER_BUTTON_Y));
        profiles::add_controller(live_guid, saved_profile);
        require(profiles::save_controls_config(path / "controls-framework.json"), "save startup profile");
        profiles::add_controller(live_guid, profiles::get_sp_controller_profile_index());
        require(profiles::load_controls_config(path / "controls-framework.json"), "reload startup profile");
        lambo::ui::initialize_frontend_controllers();
        require(profiles::get_input_profile_for_player(0, InputDevice::Controller) == saved_profile,
            "startup lost persisted controller profile");
        // A delayed added event must not open a second reference or reset mappings.
        SDL_Event duplicate{};
        duplicate.type = SDL_CONTROLLERDEVICEADDED;
        duplicate.cdevice.which = startup_device;
        recompinput::handle_event(duplicate);
        require(profiles::get_input_profile_for_player(0, InputDevice::Controller) == saved_profile,
            "duplicate device event reset profile");
        SDL_VirtualJoystickDesc preferred_desc{};
        preferred_desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        preferred_desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        preferred_desc.naxes = 6;
        preferred_desc.nbuttons = 15;
        preferred_desc.vendor_id = 0x1209;
        preferred_desc.product_id = 2;
        preferred_desc.name = "Preferred startup controller";
        const int preferred_device = SDL_JoystickAttachVirtualEx(&preferred_desc);
        require(preferred_device >= 0, "preferred controller attach");
        char preferred_guid[33]{};
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(preferred_device), preferred_guid, sizeof(preferred_guid));
        legacy.preferred_controller_guid = preferred_guid;
        legacy.profiles[preferred_guid] = legacy.profiles[guid];
        require(lambo::controls::save_config(legacy, path / "controls.json").saved, "preferred fixture save");
        lambo::ui::import_frontend_profiles();
        lambo::ui::initialize_frontend_controllers();
        const auto preferred_instance = SDL_JoystickGetDeviceInstanceID(preferred_device);
        auto* preferred_controller = get_controller_from_joystick_id(preferred_instance);
        require(preferred_controller && players::get_player(0).controller == preferred_controller,
            "legacy preferred device lost to enumeration order");
        require(players::get_number_of_assigned_players() == 1, "startup unexpectedly assigned extra players");
        require(profiles::get_input_profile_for_player(0, InputDevice::Controller) ==
            profiles::get_input_profile_by_key(std::string("legacy-") + preferred_guid),
            "actual SDL device did not inherit its legacy profile");
        SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(preferred_controller), SDL_CONTROLLER_BUTTON_Y, 1);
        SDL_JoystickUpdate();
        poll_inputs();
        profiles::get_n64_input(0, &startup_buttons, &startup_x, &startup_y);
        require(startup_buttons & 0x8000, "imported startup mapping did not reach guest A");
        remove_controller_state(preferred_instance);
        SDL_GameControllerClose(preferred_controller);
        SDL_JoystickDetachVirtual(preferred_device);
        lambo::ui::initialize_frontend_controllers();
        require(players::get_player(0).controller == get_controller_from_joystick_id(startup_instance),
            "missing preferred device did not fall back to connected controller");
        remove_controller_state(startup_instance);
        SDL_GameControllerClose(players::get_player(0).controller);
        require(SDL_GameControllerFromInstanceID(startup_instance) == nullptr,
            "duplicate device event leaked a controller reference");
        SDL_JoystickDetachVirtual(startup_device);
        lambo::ui::initialize_frontend_controllers();

        // Controllers that connect, disconnect and return after startup.
        const auto deliver_device_events = [] {
            SDL_JoystickUpdate();
            SDL_Event event;
            while (SDL_PollEvent(&event))
                if (event.type == SDL_CONTROLLERDEVICEADDED || event.type == SDL_CONTROLLERDEVICEREMOVED)
                    lambo::ui::handle_controller_device_event(event);
        };
        const auto attach = [&](Uint16 product) {
            SDL_VirtualJoystickDesc desc{};
            desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
            desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
            desc.naxes = 6;
            desc.nbuttons = 15;
            desc.vendor_id = 0x1209;
            desc.product_id = product;
            desc.name = "Late controller";
            const int device = SDL_JoystickAttachVirtualEx(&desc);
            require(device >= 0, "late controller attach");
            const auto instance = SDL_JoystickGetDeviceInstanceID(device);
            deliver_device_events();
            return instance;
        };
        const auto detach = [&](SDL_JoystickID instance) {
            for (int device = 0; device < SDL_NumJoysticks(); ++device)
                if (SDL_JoystickGetDeviceInstanceID(device) == instance) {
                    SDL_JoystickDetachVirtual(device);
                    break;
                }
            deliver_device_events();
        };
        const auto uses = [](int player, SDL_JoystickID instance) {
            auto* controller = players::get_player(player).controller;
            return controller && controller == get_controller_from_joystick_id(instance);
        };
        SDL_FlushEvents(SDL_CONTROLLERDEVICEADDED, SDL_CONTROLLERDEVICEREMOVED);
        require(players::get_player(0).keyboard_enabled, "player one does not start on the keyboard");
        const auto late = attach(10);
        require(uses(0, late) && !players::get_player(0).keyboard_enabled,
            "a controller that connects after startup is not given to player one");
        SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(players::get_player(0).controller), SDL_CONTROLLER_BUTTON_A, 1);
        SDL_JoystickUpdate();
        poll_inputs();
        profiles::get_n64_input(0, &startup_buttons, &startup_x, &startup_y);
        require(startup_buttons & 0x8000, "a late controller does not drive guest A");
        const auto second = attach(11);
        require(uses(0, late), "a second controller took player one from the first");
        detach(late);
        require(uses(0, second), "player one did not move to the remaining controller");
        detach(second);
        require(players::get_player(0).keyboard_enabled && !players::get_player(0).controller &&
                profiles::get_input_profile_for_player(0, InputDevice::Keyboard) >= 0,
            "player one did not fall back to the keyboard");
        auto returned = attach(10);
        require(uses(0, returned), "a controller did not return to player one");
        // Assigned by hand: player one keeps the keyboard, player two the controller.
        playerassignment::start();
        playerassignment::add_keyboard_player();
        playerassignment::add_controller_player(players::get_player(0).controller);
        playerassignment::commit_player_assignment();
        const auto stranger = attach(12);
        require(players::get_player(0).keyboard_enabled && !players::get_player(0).controller && uses(1, returned),
            "a new controller changed devices the player assigned");
        detach(returned);
        require(players::get_player(0).keyboard_enabled && !uses(1, stranger),
            "another controller took an assigned player");
        returned = attach(10);
        require(players::get_player(0).keyboard_enabled && uses(1, returned),
            "a controller did not return to its assigned player");
        playerassignment::start();
        playerassignment::add_keyboard_player();
        playerassignment::commit_player_assignment();
        detach(returned);
        detach(stranger);
        const auto ignored = attach(10);
        require(players::get_player(0).keyboard_enabled && !players::get_player(0).controller,
            "a controller replaced a keyboard the player chose");
        detach(ignored);
        lambo::ui::initialize_frontend_controllers();
        profiles::set_input_profile_for_player(0, p1, InputDevice::Keyboard);
        playerassignment::start();
        SDL_Event idle{};
        playerassignment::process_sdl_event(&idle); // Flush the previous modal close.
        SDL_GameController* controllers[4]{};
        for (int i = 0; i < 4; ++i) {
            const int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 0);
            require(device >= 0, "virtual controller attach");
            controllers[i] = SDL_GameControllerOpen(device);
            require(controllers[i] != nullptr, "virtual controller open");
            const auto instance = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controllers[i]));
            add_controller_state(instance, controllers[i]);
            SDL_Event event{};
            event.type = SDL_CONTROLLERBUTTONDOWN;
            event.cbutton.which = instance;
            event.cbutton.button = SDL_CONTROLLER_BUTTON_A;
            playerassignment::process_sdl_event(&event);
        }
        playerassignment::commit_player_assignment();
        require(profiles::get_input_profile_for_player(0, InputDevice::Keyboard) == -1, "reassignment retained keyboard on controller player");
        require(players::get_number_of_assigned_players() == 4, "four-player assignment");
        for (int i = 0; i < 4; ++i) {
            const int profile = profiles::add_input_profile("virtual-" + std::to_string(i), "Virtual", InputDevice::Controller, true);
            profiles::set_input_binding(profile, GameInput::A, 0, InputField::controller_digital(SDL_GameControllerButton(i)));
            profiles::set_input_profile_for_player(i, profile, InputDevice::Controller);
            SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(controllers[i]), i, 1);
        }
        SDL_JoystickUpdate();
        poll_inputs();
        for (int i = 0; i < 4; ++i) {
            uint16_t buttons = 0; float x = 0, y = 0;
            profiles::get_n64_input(i, &buttons, &x, &y);
            require(buttons == 0x8000, "assigned controller did not reach its player");
        }
        SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(controllers[2]), 2, 0);
        SDL_JoystickUpdate();
        poll_inputs();
        for (int i = 0; i < 4; ++i) {
            uint16_t buttons = 0; float x = 0, y = 0;
            profiles::get_n64_input(i, &buttons, &x, &y);
            require(buttons == (i == 2 ? 0 : 0x8000), "cross-player input leakage");
        }
        // The camera takes the right stick and Select during a race only.
        {
            std::vector<uint8_t> guest(0x924000);
            const auto guest_half = [&](uint32_t address, int16_t value) {
                std::memcpy(guest.data() + ((address - 0x80000000u) ^ 2), &value, sizeof(value));
            };
            guest_half(0x800CE6AC, 8);
            guest_half(0x800CE6B0, 3);
            guest_half(0x800CE6A4, 2);
            const int stick_profile = profiles::get_input_profile_for_player(0, InputDevice::Controller);
            profiles::set_input_binding(stick_profile, GameInput::C_RIGHT, 0,
                InputField::controller_analog(SDL_CONTROLLER_AXIS_RIGHTX, true));
            auto* joystick = SDL_GameControllerGetJoystick(controllers[0]);
            SDL_JoystickSetVirtualButton(joystick, 0, 0);
            SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_RIGHTX, 32767);
            SDL_JoystickUpdate();
            const auto read_buttons = [&] {
                set_right_analog_suppressed(lambo::ui::sample_frontend_camera(0));
                uint16_t buttons = 0; float x = 0, y = 0;
                profiles::get_n64_input(0, &buttons, &x, &y);
                set_right_analog_suppressed(false);
                return buttons;
            };
            SDL_Event select{};
            select.type = SDL_CONTROLLERBUTTONDOWN;
            select.cbutton.which = SDL_JoystickInstanceID(joystick);
            select.cbutton.button = SDL_CONTROLLER_BUTTON_BACK;
            // Every check goes through the routing that main.cpp applies, with
            // Select bound to the menu toggle as it is by default.
            using lambo::ui::EventRoute;
            const auto route = [](SDL_Event event, bool overlay = false) {
                return lambo::ui::route_event(event, true, overlay);
            };
            const auto pressed = [](SDL_Event event, bool down) {
                event.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
                return event;
            };
            const auto next = [&](int channel) { return lambo_camera_control_view(guest.data(), channel, 1); };
            // The menu finds its binding through the controller, not the player.
            const auto stick_guid = profiles::get_guid_from_sdl_controller(controllers[0]);
            const int menu_profile_before = profiles::get_controller_profile_index_from_sdl_controller(controllers[0]);
            const int shipped = profiles::add_input_profile("shipped-menu", "Shipped menu", InputDevice::Controller, true);
            profiles::reset_profile_bindings(shipped, InputDevice::Controller);
            profiles::add_controller(stick_guid, shipped);
            require(recompui::is_config_open_event(select), "the fixture has no default menu binding on Select");
            require(read_buttons() == 0x0001, "the right stick lost its C button outside a race");
            require(route(select) == EventRoute::ToggleSettings, "Select must open the menu outside a race");
            require(lambo::ui::route_event(select, false, false) == EventRoute::Frontend, "Select acted before the game started");
            lambo_camera_control_tick(guest.data());
            require(read_buttons() == 0, "the camera stick still presses a C button");
            for (int i = 0; i < 5; ++i) lambo_camera_control_tick(guest.data());
            require(lambo_camera_control_orbit(guest.data(), 1, 0) != 0.0f, "the right stick did not reach the camera");
            require(lambo_camera_control_orbit(guest.data(), 2, 0) == 0.0f, "one stick turned both cameras");
            require(next(1) == 1 && next(2) == 1, "the race did not start in its own view");
            require(route(select) == EventRoute::Used, "Select opened the menu in a race");
            require(next(1) == 2 && next(2) == 1, "Select did not change that player's view");
            require(route(pressed(select, false)) == EventRoute::Used, "the menu saw a release without its press");
            require(route(pressed(select, false)) == EventRoute::Frontend, "a second release was taken");

            // Two players hold Select at the same time. Each release is its own.
            SDL_Event second = select;
            second.cbutton.which = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controllers[1]));
            next(1);
            require(route(select) == EventRoute::Used && route(second) == EventRoute::Used, "two players cannot press together");
            require(next(1) == 2 && next(2) == 2, "a player lost a press");
            require(route(pressed(select, false)) == EventRoute::Used && route(pressed(second, false)) == EventRoute::Used,
                    "a release leaked to the menu");
            // A release after the overlay opened still belongs to the camera; a press does not.
            require(route(select) == EventRoute::Used, "third press");
            require(route(pressed(select, false), true) == EventRoute::Used, "the open menu saw the camera's release");
            require(route(select, true) == EventRoute::ToggleSettings, "Select did not close the menu");

            // A player who bound Select or the right stick to driving keeps both.
            profiles::set_input_binding(stick_profile, GameInput::L, 0, InputField::controller_digital(SDL_CONTROLLER_BUTTON_BACK));
            require(route(select) == EventRoute::ToggleSettings, "the camera took a bound button");
            profiles::clear_input_binding(stick_profile, GameInput::L);
            profiles::set_input_binding(stick_profile, GameInput::Z, 0,
                InputField::controller_analog(SDL_CONTROLLER_AXIS_RIGHTY, false));
            require(read_buttons() == 0x0001, "the camera took a stick that drives the car");
            profiles::clear_input_binding(stick_profile, GameInput::Z);
            // So does player one with an analog pedal on it.
            auto& pedals = recompui::config::get_config("driving-controls");
            const auto old_mode = pedals.get_option_value("throttle_mode");
            const auto old_axis = pedals.get_option_value("throttle_axis");
            pedals.set_option_value("throttle_mode", uint32_t(lambo::controls::PedalMode::Analog));
            pedals.set_option_value("throttle_axis", uint32_t(lambo::controls::LogicalAxis::RightY) + 1);
            require(pedals.save_config() && read_buttons() == 0x0001, "the camera took a stick with a pedal");
            pedals.set_option_value("throttle_mode", old_mode);
            pedals.set_option_value("throttle_axis", old_axis);
            require(pedals.save_config() && read_buttons() == 0, "the stick did not come back");

            // V is Select for the keyboard player.
            SDL_Event key{};
            key.type = SDL_KEYDOWN;
            key.key.keysym.scancode = SDL_SCANCODE_V;
            key.key.keysym.sym = SDLK_v;
            require(route(key) == EventRoute::Frontend, "V acted without a keyboard player");
            // The assignment screen sets this; the framework has no setter.
            auto& keyboard_player = const_cast<Player&>(players::get_player(1));
            const bool had_keyboard = keyboard_player.keyboard_enabled;
            keyboard_player.keyboard_enabled = true;
            next(2);
            require(route(key) == EventRoute::Used && next(2) == 2, "V did not change the view");
            SDL_Event repeat = key;
            repeat.key.repeat = 1;
            require(route(repeat) == EventRoute::Used && next(2) == 1, "holding V stepped again");
            key.type = SDL_KEYUP;
            require(route(key) == EventRoute::Used && route(key) == EventRoute::Frontend, "the release of V was not matched");
            // The setting turns both off, and Select opens the menu again.
            key.type = SDL_KEYDOWN;
            lambo::camera::Settings no_button;
            no_button.view_button = false;
            lambo::camera::publish_settings(no_button);
            require(route(select) == EventRoute::ToggleSettings && route(key) == EventRoute::Frontend, "the option did not turn the buttons off");
            lambo::camera::publish_settings({});
            keyboard_player.keyboard_enabled = had_keyboard;

            // Pausing gives both back.
            guest_half(0x800CE808, 1);
            lambo_camera_control_tick(guest.data());
            require(read_buttons() == 0x0001 && route(select) == EventRoute::ToggleSettings, "pause kept the camera controls");

            if (menu_profile_before >= 0) profiles::add_controller(stick_guid, menu_profile_before);
            // Saved profiles get the second handbrake button once per file.
            const auto handbrake = InputField::controller_digital(SDL_CONTROLLER_BUTTON_LEFTSTICK);
            const auto second_binding = [&] { return profiles::get_input_binding(stick_profile, GameInput::C_RIGHT, 1); };
            constexpr char migration[] = "lambo_left_stick_handbrake";
            const auto controls_file = lambo::config::app_config_dir() / "controls-framework.json";
            const auto saved_marker = [&] {
                std::ifstream input(controls_file);
                nlohmann::json saved = nlohmann::json::parse(input, nullptr, false);
                return saved.is_object() && saved.contains("migrations") &&
                       saved["migrations"] == nlohmann::json::array({migration});
            };
            require(!profiles::has_migration(migration), "the handbrake button was added early");
            // A folder in the file's place makes the save fail.
            const auto aside = lambo::config::app_config_dir() / "controls-aside.json";
            const bool had_file = std::filesystem::exists(controls_file);
            if (had_file) std::filesystem::rename(controls_file, aside);
            std::filesystem::create_directories(controls_file / "in-the-way");
            lambo::ui::ensure_handbrake_binding();
            require(second_binding() == handbrake, "a failed save lost the button for this session");
            std::filesystem::remove_all(controls_file);
            require(!saved_marker(), "a failed save left a marker");
            require(profiles::save_controls_config(controls_file) && saved_marker(), "a later save dropped the marker");
            profiles::set_input_binding(stick_profile, GameInput::C_RIGHT, 1, InputField{});
            lambo::ui::ensure_handbrake_binding();
            require(second_binding().is_empty(), "a cleared handbrake button came back");
            std::filesystem::remove(controls_file);
            if (had_file) std::filesystem::rename(aside, controls_file);
            profiles::clear_input_binding(stick_profile, GameInput::C_RIGHT);
            SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_RIGHTX, 0);
            guest_half(0x800CE6AC, 6);
            lambo_camera_control_tick(guest.data());
        }
        // Menu actions must resolve through the pressing controller's own profile.
        // An unassigned pad used to read player one's profile index, which this port
        // sets to -1, so the shoulder tab buttons produced no menu action.
        const int menu_device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 0);
        require(menu_device >= 0, "menu controller attach");
        SDL_Event menu_added{};
        menu_added.type = SDL_CONTROLLERDEVICEADDED;
        menu_added.cdevice.which = menu_device;
        recompinput::handle_event(menu_added);
        const auto menu_instance = SDL_JoystickGetDeviceInstanceID(menu_device);
        SDL_GameController* menu_controller = get_controller_from_joystick_id(menu_instance);
        require(menu_controller != nullptr, "menu controller not registered");
        profiles::set_input_profile_for_player(0, -1, InputDevice::Controller);
        SDL_ControllerButtonEvent shoulder{};
        shoulder.which = menu_instance;
        shoulder.button = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
        require(cont_button_to_key(shoulder) == SDLK_F16, "unassigned controller lost tab-left");
        shoulder.button = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
        require(cont_button_to_key(shoulder) == SDLK_F17, "unassigned controller lost tab-right");
        // The quit confirmation is a recompui prompt and dismisses on the Back menu
        // action, so the pressing controller's Back binding is what has to reach it.
        // The default controller profile binds Back to the west button, and a remapped
        // Back has to move the action with it rather than leave it on that button.
        const int menu_profile = profiles::get_controller_profile_index_from_sdl_controller(menu_controller);
        require(menu_profile >= 0, "menu controller profile not resolved");

        // The host's pre-draw refresh decision and queued menu opening share
        // this production resolver, including both bindings and profile modes.
        SDL_Event open_event{};
        open_event.type = SDL_KEYDOWN;
        open_event.key.keysym.scancode = SDL_SCANCODE_X;
        require(!recompui::is_config_open_event(open_event), "gameplay key refreshes hidden settings");
        open_event.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
        open_event.key.keysym.sym = SDLK_ESCAPE;
        require(recompui::is_config_open_event(open_event), "Escape lost opening-frame refresh");
        open_event.type = SDL_KEYUP;
        require(!recompui::is_config_open_event(open_event), "release opens config");
        open_event.type = SDL_CONTROLLERAXISMOTION;
        require(!recompui::is_config_open_event(open_event), "axis motion opens config");
        open_event.type = SDL_CONTROLLERBUTTONDOWN;
        open_event.cbutton.which = menu_instance;
        const auto check_open_button = [&](int button) {
            open_event.cbutton.button = Uint8(button);
            return recompui::is_config_open_event(open_event);
        };
        for (int button = 0; button < SDL_CONTROLLER_BUTTON_MAX; ++button) {
            const auto primary = profiles::get_input_binding(menu_profile, GameInput::TOGGLE_MENU, 0);
            const auto secondary = profiles::get_input_binding(menu_profile, GameInput::TOGGLE_MENU, 1);
            const bool expected = (primary.input_type != InputType::None && primary.input_id == button) ||
                (secondary.input_type != InputType::None && secondary.input_id == button);
            require(check_open_button(button) == expected, "default menu event mismatch");
        }
        profiles::set_input_binding(menu_profile, GameInput::TOGGLE_MENU, 0,
            InputField::controller_digital(SDL_CONTROLLER_BUTTON_Y));
        profiles::set_input_binding(menu_profile, GameInput::TOGGLE_MENU, 1,
            InputField::controller_digital(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
        require(check_open_button(SDL_CONTROLLER_BUTTON_Y), "primary remap lost refresh");
        require(check_open_button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER), "secondary remap lost refresh");
        require(!check_open_button(SDL_CONTROLLER_BUTTON_BACK), "old binding still refreshes");
        open_event.cbutton.which = 9999;
        require(!check_open_button(SDL_CONTROLLER_BUTTON_Y), "unknown multiplayer pad opens config");
        players::set_single_player_mode(true);
        const int single_profile = profiles::get_sp_controller_profile_index();
        for (int button = 0; button < SDL_CONTROLLER_BUTTON_MAX; ++button) {
            const auto primary = profiles::get_input_binding(single_profile, GameInput::TOGGLE_MENU, 0);
            const auto secondary = profiles::get_input_binding(single_profile, GameInput::TOGGLE_MENU, 1);
            const bool expected = (primary.input_type != InputType::None && primary.input_id == button) ||
                (secondary.input_type != InputType::None && secondary.input_id == button);
            require(check_open_button(button) == expected, "single-player profile resolution changed");
        }
        players::set_single_player_mode(false);
        profiles::reset_input_binding(menu_profile, InputDevice::Controller, GameInput::TOGGLE_MENU);
        SDL_ControllerButtonEvent back_button{};
        back_button.which = menu_instance;
        back_button.button = SDL_CONTROLLER_BUTTON_WEST;
        // Measure, then restore, then assert. require() returns from main, so
        // asserting inline would leave the shared profile remapped for whatever
        // runs next.
        const int default_back = cont_button_to_key(back_button);
        profiles::set_input_binding(menu_profile, GameInput::BACK_MENU, 0,
            InputField::controller_digital(SDL_CONTROLLER_BUTTON_Y));
        const int remapped_old_button = cont_button_to_key(back_button);
        back_button.button = SDL_CONTROLLER_BUTTON_Y;
        const int remapped_new_button = cont_button_to_key(back_button);
        profiles::reset_input_binding(menu_profile, InputDevice::Controller, GameInput::BACK_MENU);
        back_button.button = SDL_CONTROLLER_BUTTON_WEST;
        const int after_reset = cont_button_to_key(back_button);

        require(default_back == SDLK_F15, "default Back (B) produced no Back menu action");
        require(remapped_old_button == 0, "remapped Back left the previous button bound");
        require(remapped_new_button == SDLK_F15, "remapped Back produced no Back menu action");
        require(after_reset == SDLK_F15, "reset did not restore the default Back binding");
        // An unresolved device has no profile at all; menu actions must be inert while
        // the profile-free D-pad fallback still works.
        SDL_ControllerButtonEvent unknown_pad{};
        unknown_pad.which = 9999;
        unknown_pad.button = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
        require(cont_button_to_key(unknown_pad) == 0, "unresolved device shoulder button produced a menu key");
        unknown_pad.button = SDL_CONTROLLER_BUTTON_DPAD_UP;
        require(cont_button_to_key(unknown_pad) == SDLK_UP, "unresolved device lost the d-pad fallback");
        remove_controller_state(menu_instance);
        SDL_GameControllerClose(menu_controller);
        SDL_JoystickDetachVirtual(menu_device);
        check_trigger_feedback();
        SDL_Quit();
        // Seed nondefault cross-tab values so the review must disclose every
        // live change it will make. The preset stages renderer fields and defers
        // live enhancement changes until Apply, so the existing Graphics
        // Discard covers the whole action.
        lambo::config::set_no_lod(true);
        lambo::config::set_global_draw_distance(1.5);
        lambo::config::set_widescreen_fog_match(true);
        lambo::config::set_widescreen_sky_match(true);
        lambo::config::set_rt_shadows(true);
        const auto before_preset = lambo::config::current_graphics();
        const bool before_lod = lambo::config::no_lod();
        const double before_distance = lambo::config::global_draw_distance();
        const bool before_fog_match = lambo::config::widescreen_fog_match();
        const bool before_sky_match = lambo::config::widescreen_sky_match();
        const bool before_rt_shadows = lambo::config::rt_shadows();
        graphics.set_option_value("performance_preset", uint32_t(1));
        require(preset_review.find("Graphics:") != std::string::npos &&
                preset_review.find("Enhancements when Graphics Apply runs:") != std::string::npos &&
                preset_review.find("Debug when Graphics Apply runs:") != std::string::npos &&
                preset_review.find("Discard cancels") != std::string::npos &&
                preset_review.find("environment overrides") != std::string::npos,
                "review prompt does not identify the destination tabs and lifecycle");
        for (const char* copy : {
                "Resolution = 2x original", "Supersampling = Off", "Anti-aliasing = None",
                "Frame rate = Original", "High-precision colour = Off",
                "Track detail = Original", "Draw distance = Original",
                "Clearer fog in 3-4 player races = Off", "Sky in 3-4 player races = Off",
                "Ray-traced shadows = Off"}) {
            require(preset_review.find(copy) != std::string::npos,
                    "review prompt omits a value changed by the preset");
        }
        require(graphics.is_dirty(), "reviewed preset selection did not stage its action");
        require(lambo::config::current_graphics() == before_preset,
                "review prompt changed the running game before a decision");
        cancel_preset_prompt();
        require(!graphics.is_dirty() &&
                std::get<uint32_t>(graphics.get_temp_option_value("performance_preset")) == 0 &&
                lambo::config::current_graphics() == before_preset,
                "cancelling the preset review did not restore Keep/current choices");
        graphics.clear_config_option_updates();
        graphics.set_option_value("performance_preset", uint32_t(1));
        confirm_preset_prompt();
        const auto preset_updates = graphics.get_config_option_updates();
        for (const char* key : {"res_option", "ds_option", "msaa_option", "rr_option", "hpfb_option"}) {
            const auto index = graphics.get_config_schema().options_by_id.at(key);
            bool value_updated = false;
            for (const auto& update : preset_updates) {
                if (update.option_index != index) continue;
                for (auto type : update.updates)
                    value_updated |= type == recomp::config::ConfigOptionUpdateType::Value;
            }
            require(value_updated, "preset did not refresh a renderer widget's staged value");
        }
        require(graphics.is_dirty(), "preset did not stage an edit");
        require(lambo::config::current_graphics() == before_preset &&
                lambo::config::no_lod() == before_lod &&
                lambo::config::global_draw_distance() == before_distance,
                "preset changed the running game before Apply");
        graphics.revert_temp_config();
        require(!graphics.is_dirty() && lambo::config::current_graphics() == before_preset &&
                lambo::config::no_lod() == before_lod &&
                lambo::config::global_draw_distance() == before_distance &&
                lambo::config::widescreen_fog_match() == before_fog_match &&
                lambo::config::widescreen_sky_match() == before_sky_match &&
                lambo::config::rt_shadows() == before_rt_shadows,
                "Discard leaked preset changes");
        const double unrelated_manual_rate =
            std::get<double>(graphics.get_temp_option_value("rr_manual_value")) + 1.0;
        graphics.set_option_value("rr_manual_value", unrelated_manual_rate);
        require(graphics.save_config(), "unrelated Graphics Apply after Discard failed");
        require(lambo::config::current_graphics().rr_manual_value == int(unrelated_manual_rate),
                "unrelated Graphics edit was not applied after Discard");
        require(lambo::config::no_lod() == before_lod &&
                lambo::config::global_draw_distance() == before_distance &&
                lambo::config::widescreen_fog_match() == before_fog_match &&
                lambo::config::widescreen_sky_match() == before_sky_match,
                "later Graphics save reapplied discarded preset changes");
        lambo::config::flush_pending_graphics_updates();
        nlohmann::json before_preset_json;
        { std::ifstream file(path / "graphics.json"); file >> before_preset_json; }
        graphics.set_option_value("performance_preset", uint32_t(1));
        confirm_preset_prompt();
        require(graphics.save_config(), "preset Apply failed");
        const auto low = lambo::config::current_graphics();
        require(low.res_option == Resolution::Original2x && low.ds_option == lambo::config::kDsMultiplier1x &&
                low.msaa_option == Antialiasing::None && low.rr_option == RefreshRate::Original &&
                low.hpfb_option == HighPrecisionFramebuffer::Off, "low hardware renderer choices");
        require(!lambo::config::no_lod() && lambo::config::global_draw_distance() == 1.0 &&
                !lambo::config::widescreen_fog_match() && !lambo::config::widescreen_sky_match() &&
                !lambo::config::rt_shadows(),
                "preset did not restore stock geometry/distance/multiplayer/shadow policy");
        require(!graphics.is_dirty() && std::get<uint32_t>(graphics.get_option_value("performance_preset")) == 0,
                "preset action was not reset after Apply");
        lambo::config::flush_pending_graphics_updates();
        { std::ifstream file(path / "graphics.json"); nlohmann::json saved; file >> saved;
          for (const char* key : {"future_option", "texture_pack", "camera_distance_scale", "no_lod_circuit", "api_option", "ar_option", "wm_option", "window_width", "window_height"})
              require(saved.at(key) == before_preset_json.at(key), "preset changed an unrelated setting");
          require(saved.at("res_option") == "Original2x" && saved.at("no_lod") == false &&
                  !saved.contains("performance_preset"), "preset must persist normal fields only"); }
        graphics.set_option_value("performance_preset", uint32_t(1));
        confirm_preset_prompt();
        graphics.set_option_value("res_option", uint32_t(Resolution::Original));
        require(graphics.save_config() && lambo::config::current_graphics().res_option == Resolution::Original,
                "preset overwrote a later manual adjustment");
        // Every preset sets exactly the values of its scenario, which play the game with them.
        // Every preset follows every other one, so none can lean on what the last one left.
        const auto read = [](const std::filesystem::path& file) {
            std::ifstream stream(file);
            nlohmann::json document;
            stream >> document;
            return document;
        };
        // The scenarios run anywhere, so theirs are the values without ray tracing.
        lambo::rt::shadow_feedback_note_capability_missing(true);
        lambo::rt::shadow_feedback_note_backend(true);
        const std::pair<uint32_t, const char*> all_presets[] = {
            {1, "low-hardware"}, {2, "modern"}, {1, "low-hardware"}, {3, "ultra"}, {1, "low-hardware"}, {4, "authentic"}, {2, "modern"},
            {3, "ultra"}, {2, "modern"}, {4, "authentic"}, {3, "ultra"}, {4, "authentic"}, {1, "low-hardware"}};
        // Not part of every preset, but Authentic has to turn it off.
        lambo::config::set_choice(lambo::config::Choice::DynamicResolution, 1);
        lambo::ui::refresh_frontend_settings();
        for (const auto& [value, name] : all_presets) {
            const auto wanted = read(std::filesystem::path(LAMBO_SCENARIOS) / ("preset-" + std::string(name) + ".json")).at("graphics");
            lambo::config::flush_pending_graphics_updates();
            const auto saved = read(path / "graphics.json");
            const auto running = lambo::config::current_graphics();
            graphics.set_option_value("performance_preset", value);
            confirm_preset_prompt();
            require(graphics.is_dirty(), "a preset waits for Apply");
            graphics.revert_temp_config();
            lambo::config::flush_pending_graphics_updates();
            require(!graphics.is_dirty() && lambo::config::current_graphics() == running && read(path / "graphics.json") == saved,
                    "Discard leaves the saved file alone");
            graphics.set_option_value("performance_preset", value);
            confirm_preset_prompt();
            require(graphics.save_config(), "a preset applies");
            lambo::config::flush_pending_graphics_updates();
            const auto now = read(path / "graphics.json");
            for (const auto& [key, setting] : now.items()) {
                const bool same = wanted.contains(key) ? setting == wanted.at(key) : saved.contains(key) && setting == saved.at(key);
                if (!same) throw std::runtime_error("preset " + std::string(name) + " left " + key + " at " + setting.dump());
            }
            for (const auto& [key, setting] : wanted.items()) require(now.contains(key), "a preset saves each of its values");
        }
        // Ultra turns ray-traced shadows on only where they can run, and the review says so.
        for (const bool capable : {false, true}) {
            lambo::rt::shadow_feedback_note_capability_missing(!capable);
            graphics.set_option_value("performance_preset", uint32_t(3));
            require(preset_review.find(capable ? "Ray-traced shadows = On" : "Ray-traced shadows = Off") != std::string::npos,
                    "the review names what will happen");
            confirm_preset_prompt();
            require(graphics.save_config() && lambo::config::rt_shadows() == capable && lambo::config::hdr(), "Ultra follows the graphics card");
        }
        // A preset below Ultra turns them off again.
        for (const uint32_t next : {uint32_t(2), uint32_t(1)}) {
            lambo::config::set_rt_shadows(true);
            graphics.set_option_value("performance_preset", next);
            confirm_preset_prompt();
            require(graphics.save_config() && !lambo::config::rt_shadows() && !lambo::config::hdr(), "Ultra leaves nothing behind");
            graphics.set_option_value("performance_preset", uint32_t(3));
            confirm_preset_prompt();
            require(graphics.save_config() && lambo::config::hdr(), "Ultra again");
        }
        lambo::rt::shadow_feedback_note_backend(false);
        graphics.set_option_value("performance_preset", uint32_t(3));
        require(preset_review.find("Ray-traced shadows = Off") != std::string::npos, "only DirectX 12 has them");
        cancel_preset_prompt();
        // A card without 4x anti-aliasing gets the next one that it has.
        graphics.update_enum_option_disabled("msaa_option", uint32_t(Antialiasing::MSAA4X), true);
        graphics.set_option_value("performance_preset", uint32_t(3));
        confirm_preset_prompt();
        require(graphics.save_config() && lambo::config::current_graphics().msaa_option == Antialiasing::MSAA2X, "unsupported anti-aliasing");
        graphics.update_enum_option_disabled("msaa_option", uint32_t(Antialiasing::MSAA4X), false);
        std::cout << "PASS frontend settings, Apply/Discard, presets, legacy graphics preservation and independent profiles\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
