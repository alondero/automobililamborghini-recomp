#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "lambo_config.h"
#include "lambo_setting_choices.h"
#include "lambo_settings_revision.h"
#include "lambo_frontend_settings.h"
#include "lambo_graphics_presets.h"
#include "lambo_cheats.h"
#include "lambo_player_name.h"
#include "lambo_name_keyboard.h"
#include "lambo_rt_shadow_feedback.h"
#include "lambo_frontend_input.h"
#include "lambo_prompts.h"
#include "lambo_settings_prompts.h"
#include "lambo_weather.h"
#include "recompui/config.h"
#include "recompinput/prompt.h"

namespace lambo::ui {
namespace {
using recomp::config::Config;
using recomp::config::ConfigValueVariant;
using recomp::config::OptionChangeContext;
using namespace ultramodern::renderer;
GraphicsConfig seeded_graphics;

// Index of a picker's entry in the registered schema, resolved by value.
// update_enum_option_disabled takes an index, so reordering kWindowPresets
// would otherwise silently disable the wrong row. Throws if the schema and the
// table disagree, which can only happen from a code change.
size_t window_preset_option_index(const Config& page, uint32_t value) {
    const auto& schema = page.get_config_schema();
    const auto& options = std::get<recomp::config::ConfigOptionEnum>(
        schema.options.at(schema.options_by_id.at("window_size")).variant).options;
    for (size_t index = 0; index < options.size(); ++index) {
        if (options[index].value == value) return index;
    }
    throw std::runtime_error("window size preset is missing from the picker schema");
}

// Named choices are shared with the game's OPTIONS screens. graphics.json is only
// read at startup, so a hand-edited value is known when the page is built: Custom
// is offered then, and picking it again restores it. Nothing changes a value to an
// unnamed one later. If something did, the page would show no level as selected,
// and would write nothing until the player picks one.
using namespace lambo::choices;

// Multipliers are stored as 1.0 = original and shown as 100%. Rounding only
// removes binary noise (0.65 * 100); it does not snap a hand-edited value.
double to_percent(double scale) { return std::round(scale * 100.0 * 1e6) / 1e6; }

// True while a page is being brought in line with the port. The option callbacks
// skip their setters then: showing a value must never write one, or a launch-time
// environment override would be saved just by opening the menu.
bool syncing_from_port = false;

void sync_value(Config& page, const std::string& id, ConfigValueVariant value) {
    if (page.get_option_value(id) == value) return;
    struct Scope {
        const bool previous = syncing_from_port;
        Scope() { syncing_from_port = true; }
        ~Scope() { syncing_from_port = previous; }
    } scope;
    page.update_option_value(id, value);
    if (page.requires_confirmation) page.apply_option_value(id);
}

void seed_graphics() {
    namespace port = lambo::config;
    auto& page = recompui::config::get_graphics_config();
    const auto cfg = lambo::config::current_graphics();
#define ENUM(field) sync_value(page, #field, static_cast<uint32_t>(cfg.field))
    ENUM(res_option); ENUM(wm_option); ENUM(hr_option); ENUM(api_option);
    ENUM(ar_option); ENUM(msaa_option); ENUM(rr_option); ENUM(hpfb_option);
    ENUM(ds_option);
#undef ENUM
    sync_value(page, "rr_manual_value", double(cfg.rr_manual_value));
    // This is an action on existing fields, not another persisted graphics mode.
    sync_value(page, "performance_preset", kKeepGraphicsChoices);
    // Picker state for the (possibly hand-edited) live size. The picker applies
    // with this page's Apply button; seeding only updates the displayed value.
    const auto size = port::window_size();
    const uint32_t live_preset = window_preset_from_size(size.width, size.height);
    sync_value(page, "window_size", live_preset);
    // Custom means "keep the current size", so grey it out unless Custom is
    // already the live size. Selecting it over a preset would be a no-op.
    page.update_enum_option_disabled("window_size",
        uint32_t(window_preset_option_index(page, kWindowPresetCustom)),
        live_preset != kWindowPresetCustom);
    // No texture_pack entry: the Mods tab owns pack installation, activation and
    // ordering. The legacy graphics.json key stays readable by lambo_config and
    // is preserved verbatim by the save path, so an existing pack keeps loading.
    sync_value(page, "texture_dump", port::texture_dump_dir());
    sync_value(page, "dynamic_resolution", uint32_t(port::choice(port::Choice::DynamicResolution)));
    sync_value(page, "performance_overlay", uint32_t(port::choice(port::Choice::PerformanceOverlay)));
    sync_value(page, "post_tonemap", uint32_t(port::choice(port::Choice::ToneMap)));
    sync_value(page, "car_reflections", uint32_t(port::choice(port::Choice::CarReflections)));
    sync_value(page, "post_bloom", uint32_t(port::choice(port::Choice::Bloom)));
    sync_value(page, "post_motion_blur", to_percent(port::post_motion_blur()));
    sync_value(page, "post_vignette", port::post_vignette());
    sync_value(page, "hdr", port::hdr());
    sync_value(page, "hdr_highlights", to_percent(port::hdr_highlights()));
    sync_value(page, "hdr_paper_white", port::hdr_paper_white());
    sync_value(page, "hdr_peak_brightness", uint32_t(port::hdr_peak_brightness()));
    page.revert_temp_config();
    seeded_graphics = cfg;
}

void apply_graphics() {
    auto& page = recompui::config::get_graphics_config();
    auto cfg = lambo::config::current_graphics();
#define ENUM(field) { const auto value = static_cast<decltype(cfg.field)>(std::get<uint32_t>(page.get_option_value(#field))); if (value != seeded_graphics.field) cfg.field = value; }
    ENUM(res_option); ENUM(wm_option); ENUM(hr_option); ENUM(api_option);
    ENUM(ar_option); ENUM(msaa_option); ENUM(rr_option); ENUM(hpfb_option);
    ENUM(ds_option);
#undef ENUM
    const int rate = int(std::get<double>(page.get_option_value("rr_manual_value")));
    if (rate != seeded_graphics.rr_manual_value) cfg.rr_manual_value = rate;
    // developer_mode is not read here: the Debug tab owns it, and cfg starts
    // from current_graphics() so Apply carries the Debug tab's value through.
    lambo::config::apply_graphics(cfg);
}

void set_rt_shadows_with_feedback(bool enabled) {
    lambo::config::set_rt_shadows(enabled);
    // Renderer setup has already resolved automatic selection, fallback and
    // device capabilities. Do not wait for a race workload before telling the
    // player why a known-unsupported toggle cannot take effect.
    if (enabled && lambo::config::rt_shadows()) {
        if (lambo::rt::shadow_feedback_using_unvalidated_backend()) {
            lambo::rt::shadow_feedback_report(lambo::rt::ShadowFeedbackKind::Backend);
        } else if (lambo::rt::shadow_feedback_capability_missing()) {
            lambo::rt::shadow_feedback_report(lambo::rt::ShadowFeedbackKind::Capability);
        }
    }
}

// Apply walks every option on a page, but the framework reports Permanent only for
// an option whose value changed. An unrelated Apply therefore writes nothing here.
bool committed(OptionChangeContext context) {
    return context == OptionChangeContext::Permanent && !syncing_from_port;
}

void boolean(Config& page, const std::string& id, const std::string& label, const std::string& description,
             bool initial, std::function<void(bool)> setter) {
    page.add_bool_option(id, label, description, initial);
    page.add_option_change_callback(id, [setter](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (committed(context)) setter(std::get<bool>(value));
    });
}

void number(Config& page, const std::string& id, const std::string& label, const std::string& description,
            double initial, double min, double max, double step, int precision, std::function<void(double)> setter) {
    page.add_number_option(id, label, description, min, max, step, precision, false, initial);
    page.add_option_change_callback(id, [setter](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (committed(context)) setter(std::get<double>(value));
    });
}

// A saved multiplier edited as a percentage.
void percent(Config& page, const std::string& id, const std::string& label, const std::string& description,
             double initial_scale, double min, double max, std::function<void(double)> setter) {
    page.add_number_option(id, label, description, min, max, 5, 0, true, to_percent(initial_scale));
    page.add_option_change_callback(id, [setter](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (committed(context)) setter(std::get<double>(value) / 100.0);
    });
}

void choice(Config& page, const std::string& id, const std::string& label, const std::string& description,
            const std::vector<recomp::config::ConfigOptionEnumOption>& options, uint32_t initial,
            std::function<void(uint32_t)> setter) {
    page.add_enum_option(id, label, description, options, initial);
    page.add_option_change_callback(id, [setter](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (committed(context)) setter(std::get<uint32_t>(value));
    });
}

std::string weather_round_id(int round) { return "weather_round_" + std::to_string(round + 1); }

// A setting with named values, shown with the names of graphics.json.
void named_choice(Config& page, const std::string& id, const std::string& label, const std::string& description,
                  lambo::config::Choice setting) {
    std::vector<recomp::config::ConfigOptionEnumOption> options;
    for (const char* name : lambo::config::choice_names(setting)) options.emplace_back(uint32_t(options.size()), name, name);
    choice(page, id, label, description, options, uint32_t(lambo::config::choice(setting)),
        [setting](uint32_t value) { lambo::config::set_choice(setting, int(value)); });
}

constexpr std::string_view player_name_description =
    "Player one: 1-12 letters or spaces. Also saved by the Championship name editor.";
constexpr std::string_view player_name_input_error =
    "Use 1-12 letters or spaces. Numbers, accents and symbols are not available.";
constexpr std::string_view player_name_write_error =
    "The name is valid, but the save file could not be written. "
    "Check storage permissions, then choose Apply again.";

std::string player_name_description_with_error(std::string_view error) {
    std::string description{player_name_description};
    description += "\n\n";
    description += error;
    return description;
}

void update_player_name_validation_description(const std::string& typed) {
    auto& general = recompui::config::get_general_config();
    const bool unchanged = typed == std::get<std::string>(general.get_option_value("name"));
    general.update_option_description("name",
        unchanged || lambo::player::normalize_saved_name(typed)
            ? std::string{player_name_description}
            : player_name_description_with_error(player_name_input_error));
}

// description is defaulted so this stays drop-in with the helpers above; the
// player name is the only string option here and its validation rule is only
// discoverable from the description.
void text(Config& page, const std::string& id, const std::string& label,
           std::string initial, std::function<void(std::string)> setter,
           const std::string& description = "",
           std::function<void(std::string)> temporary_callback = {}) {
    page.add_string_option(id, label, description, initial);
    page.add_option_change_callback(id, [setter, temporary_callback](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (committed(context)) {
            setter(std::get<std::string>(value));
        }
        else if (context == OptionChangeContext::Temporary && temporary_callback) {
            temporary_callback(std::get<std::string>(value));
        }
    });
}

// Whether this option alone holds an unapplied edit. is_dirty() is page-wide, so
// on General it would also report the rumble, deadzone and background-input
// sliders and wrongly freeze the name field.
bool option_pending_edit(const Config& page, const std::string& id) {
    const auto& by_id = page.get_config_schema().options_by_id;
    const auto it = by_id.find(id);
    return it != by_id.end() && page.modified_options.contains(it->second);
}
}

bool refresh_frontend_settings(bool force) {
    namespace port = lambo::config;
    static uint64_t refreshed_revision = 0;
    static uint32_t refreshed_prompt_revision = 0;
    static bool had_pending_edit = false;
    const uint64_t revision = lambo::settings::revision();
    const uint32_t prompt_revision = recompinput::prompts::revision();
    auto& graphics = recompui::config::get_graphics_config();
    auto& general = recompui::config::get_general_config();
    const bool pending_edit = graphics.is_dirty() || general.is_dirty();
    if (!force && revision == refreshed_revision && prompt_revision == refreshed_prompt_revision &&
        !pending_edit && !had_pending_edit) return false;
    // Check again after an edit ends even when no setter ran (Discard), since
    // an external update may have been held back while the page was dirty.
    had_pending_edit = pending_edit;
    refreshed_revision = revision;
    refreshed_prompt_revision = prompt_revision;
    if (!graphics.is_dirty()) seed_graphics();
    auto& enhancements = recompui::config::get_config("enhancements");
    auto& cheats = recompui::config::get_config("cheats");
    auto& debug = recompui::config::get_config("debug");
    sync_value(debug, "developer_mode", port::developer_mode());
    sync_value(debug, "rt_shadows", port::rt_shadows());
    sync_value(debug, "rt_shadow_rays", uint32_t(port::rt_shadow_rays()));
    sync_value(debug, "rt_shadow_softness", port::rt_shadow_softness());
    for (const auto& entry : lambo::cheats::catalog)
        sync_value(cheats, entry.id, lambo::cheats::enabled(entry.cheat));
    sync_value(enhancements, "fog_match", port::widescreen_fog_match());
    sync_value(enhancements, "sky_match", port::widescreen_sky_match());
    sync_value(enhancements, "track_detail", uint32_t(track_detail()));
    sync_value(enhancements, "modern_vfx", uint32_t(port::choice(port::Choice::ModernVfx)));
    sync_value(enhancements, "engine_sound", uint32_t(port::choice(port::Choice::EngineSound)));
    sync_value(enhancements, "showroom", uint32_t(port::choice(port::Choice::Showroom)));
    sync_value(enhancements, "quick_restart", uint32_t(port::choice(port::Choice::QuickRestart)));
    sync_value(enhancements, "rear_view_mirror", uint32_t(port::choice(port::Choice::RearViewMirror)));
    sync_value(enhancements, "ai_pace_mode", uint32_t(port::choice(port::Choice::AiPaceMode)));
    sync_value(enhancements, "ai_skill", double(port::number(port::Number::AiSkill)));
    sync_value(enhancements, "slipstream", uint32_t(port::choice(port::Choice::Slipstream)));
    sync_value(enhancements, "grid_order", uint32_t(port::choice(port::Choice::GridOrder)));
    sync_value(enhancements, "reverse_circuits", uint32_t(port::choice(port::Choice::ReverseCircuits)));
    sync_value(enhancements, "mirrored", uint32_t(port::choice(port::Choice::Mirrored)));
    sync_value(enhancements, "main_volume", to_percent(port::volume(port::Volume::Main)));
    sync_value(enhancements, "music_volume", to_percent(port::volume(port::Volume::Music)));
    sync_value(enhancements, "engine_volume", to_percent(port::volume(port::Volume::Engine)));
    sync_value(enhancements, "environment_volume", to_percent(port::volume(port::Volume::Environment)));
    sync_value(enhancements, "environment_sounds", uint32_t(port::choice(port::Choice::EnvironmentSounds)));
    sync_value(enhancements, "tunnel_echo", uint32_t(port::choice(port::Choice::TunnelEcho)));
    sync_value(enhancements, "exhaust_pops", uint32_t(port::choice(port::Choice::ExhaustPops)));
    sync_value(enhancements, "custom_music", uint32_t(port::choice(port::Choice::CustomMusic)));
    sync_value(enhancements, "hud_style", uint32_t(port::choice(port::Choice::HudStyle)));
    sync_value(enhancements, "weather", uint32_t(port::choice(port::Choice::Weather)));
    sync_value(enhancements, "rain_style", uint32_t(port::choice(port::Choice::RainStyle)));
    sync_value(enhancements, "rain_amount", to_percent(port::rain_amount()));
    sync_value(enhancements, "rain_droplets", port::rain_droplets());
    for (int round = 0; round < lambo::weather::kRounds; ++round)
        sync_value(enhancements, weather_round_id(round), uint32_t(port::choice(port::weather_round(round))));
    sync_value(enhancements, "wdc_scenery_brightness", to_percent(port::wdc_scenery_brightness()));
    sync_value(enhancements, "race_cars", double(port::race_cars()));
    sync_value(enhancements, "automatic_pit_stops", port::automatic_pit_stops());
    sync_value(enhancements, "native_tick_rate", uint32_t(port::native_tick_rate()));
    sync_value(enhancements, "physics_rate", uint32_t(port::physics_rate()));
    sync_value(enhancements, "handling", uint32_t(port::handling()));
    sync_value(enhancements, "glancing_walls", port::glancing_walls());
    sync_value(enhancements, "arcade_time_bonus", uint32_t(port::arcade_time_bonus()));
    sync_value(enhancements, "remove_blue_hud_bar", port::remove_blue_hud_bar());
    sync_value(enhancements, "car_select_info", port::car_select_info());
    sync_value(enhancements, "tire_display", port::tire_display());
    sync_value(enhancements, "draw_distance", draw_distance_choice());
    sync_value(enhancements, "fog_scale", to_percent(port::global_fog_scale()));
    sync_value(enhancements, "camera_distance", to_percent(port::camera_distance_scale()));
    sync_value(enhancements, "camera_height", to_percent(port::camera_height_scale()));
    sync_value(enhancements, "camera_fov", port::camera_fov_add());
    sync_value(enhancements, "camera_dynamic_fov", port::camera_dynamic_fov());
    sync_value(enhancements, "camera_chase_dynamics", port::camera_chase_dynamics());
    sync_value(enhancements, "camera_shake_strength", to_percent(port::camera_shake_strength()));
    sync_value(enhancements, "camera_extra_views", port::camera_extra_views());
    // Refreshed only while the option is clean, so a Championship save can
    // appear in the page without replacing a text edit still being typed.
    if (!option_pending_edit(general, "name")) {
        sync_value(general, "name", lambo::player::saved_name());
        update_player_name_validation_description(std::get<std::string>(general.get_temp_option_value("name")));
    }
    if (!option_pending_edit(general, "show_launcher"))
        sync_value(general, "show_launcher", port::show_launcher());
    if (!option_pending_edit(general, "skip_copyright_screen"))
        sync_value(general, "skip_copyright_screen", port::skip_copyright_screen());
    if (!option_pending_edit(general, "slip_rumble"))
        sync_value(general, "slip_rumble", port::slip_rumble());
    if (!option_pending_edit(general, "menu_stick_sensitivity"))
        sync_value(general, "menu_stick_sensitivity", to_percent(port::menu_stick_sensitivity()));
    refresh_prompt_descriptions();
    return true;
}

void create_frontend_settings(void (*create_mods_tab)()) {
    namespace settings = recompui::config;
    namespace port = lambo::config;
    // The player name is a staged text edit: player.json is written once when
    // Apply publishes the field, not on every keystroke. General is the only page
    // the framework offers for it now, so it takes the confirmation footer the
    // Driver tab had, and rumble/deadzone/background input share that footer.
    // This reference dies at the next create_*_tab call, so finish here.
    auto& general = settings::create_general_tab({.has_rumble_strength = true, .has_gyro_sensitivity = false, .has_mouse_sensitivity = false});
    general.requires_confirmation = true;
    text(general, "name", "Player Name", lambo::player::saved_name(), [](std::string name) {
        // The pre-save callback already wrote an applied edit; do not write it twice.
        if (name != lambo::player::saved_name()) lambo::player::set_saved_name(name);
    }, std::string{player_name_description}, update_player_name_validation_description);
    general.set_validation_callback([] {
        auto& page = recompui::config::get_general_config();
        const auto typed = std::get<std::string>(page.get_temp_option_value("name"));
        // An empty unset name is the factory state, not an edit. Validate only
        // once the player changes it, so a fresh install does not block the
        // rest of the General page.
        if (typed == std::get<std::string>(page.get_option_value("name"))) return std::optional<std::string>{};
        return lambo::player::normalize_saved_name(typed)
            ? std::optional<std::string>{}
            : std::optional<std::string>{"name"};
    });
    general.set_pre_save_callback([] {
        auto& page = recompui::config::get_general_config();
        const auto typed = std::get<std::string>(page.get_temp_option_value("name"));
        if (typed == std::get<std::string>(page.get_option_value("name"))) return std::optional<std::string>{};
        const auto normalized = lambo::player::normalize_saved_name(typed);
        if (!normalized) {
            update_player_name_validation_description(typed);
            return std::optional<std::string>{"name"};
        }
        if (*normalized != lambo::player::saved_name() && !lambo::player::set_saved_name(*normalized)) {
            page.update_option_description("name", player_name_description_with_error(player_name_write_error));
            return std::optional<std::string>{"name"};
        }
        if (typed != *normalized) {
            page.update_option_value("name", *normalized);
        }
        page.update_option_description("name", std::string{player_name_description});
        return std::optional<std::string>{};
    });
    boolean(general, "show_launcher", "Show launcher at startup",
        "Open the launcher first instead of going straight into the game.",
        port::show_launcher(), port::set_show_launcher);
    boolean(general, "skip_copyright_screen", "Skip copyright screen",
        "Go straight to the PRESS START screen when the game starts, without the copyright screen. Off is the original game.",
        port::skip_copyright_screen(), port::set_skip_copyright_screen);
    boolean(general, "slip_rumble", "Slip rumble (experimental)",
        "Pulse the controller when the car slides. Uses the Rumble strength above.",
        port::slip_rumble(), port::set_slip_rumble);
    percent(general, "menu_stick_sensitivity", "Menu stick sensitivity",
        "Raise this if the stick needs too much movement to change a selection in the game's menus. Steering is not affected. 100% is the original game.",
        port::menu_stick_sensitivity(), 100, 250, port::set_menu_stick_sensitivity);
    choice(general, "button_icons", "Button icons",
        "Which button pictures on-screen prompts use.<br/><br/>"
        "Automatic follows the controller you have connected. Choose a brand when an adapter or Steam Input reports the wrong one.",
        {{0, "Automatic", "Automatic"}, {1, "Xbox", "Xbox"}, {2, "PlayStation", "PlayStation"},
         {3, "Nintendo", "Nintendo"}, {4, "N64", "N64"}},
        uint32_t(recompinput::prompts::icon_style()),
        [](uint32_t value) {
            recompinput::prompts::set_icon_style(static_cast<recompinput::prompts::ButtonIconStyle>(value));
        });
    settings::set_text_entry("general", "name", open_name_keyboard);
    settings::set_tab_layout("general", {"Player, controller and startup options.<br/><br/>Choose Apply to save your changes.", {
        {"Player", {{"name"}}},
        {"Controller", {{"rumble_strength", "Rumble strength"}, {"slip_rumble"}, {"button_icons"},
                        {"joystick_deadzone", "Stick deadzone"}}},
        {"Startup", {{"show_launcher"}, {"skip_copyright_screen"}}},
        {"advanced settings", {{"menu_stick_sensitivity"},
                               {"background_input_mode", "Controller input in background"}}, true},
    }});
    auto& graphics = settings::create_graphics_tab();
    // The port remains the single owner of graphics.json, including unknown keys,
    // environment overrides, enhancement values and restart-only API changes.
    graphics.external_storage = true;
    graphics.update_option_description("api_option", "Leave this on Auto unless the game has display problems. Restart the game after changing it.");
    graphics.update_option_description("ds_option", "Draws a larger picture and shrinks it for smoother edges. Needs Resolution set to Original or Original 2x. Higher values need a faster graphics card.");
    graphics.update_option_description("hpfb_option", "Stores colours more precisely, which can reduce banding. Auto decides from your graphics card.");
    // The framework's Graphics page carries its own developer_mode option. It is
    // a diagnostic overlay rather than a graphics setting, so the Debug tab owns
    // the control and this copy is hidden to avoid two owners of one value.
    //
    // Hiding rather than deleting is forced: Config has no remove_option. The
    // hidden copy stays inert because the port replaces both graphics-tab
    // callbacks below, so the framework's apply_graphics_config() -- the only
    // other reader of this field -- cannot run from load/save. Its one direct
    // caller, graphics::toggle_fullscreen(), is reached only via
    // recompinput::handle_event, and main.cpp consumes F11/Alt-Enter before the
    // frontend handler sees them, routing F11 to update_saved_window_mode()
    // instead. If that interception is ever removed, re-check this: the
    // framework path would then publish this never-seeded default as the live
    // developer_mode.
    graphics.update_option_hidden("developer_mode", true);
    // Window size picker: common desktop resolutions. The picker obeys this
    // page's confirmation flow -- a pick only stages the value; Apply resolves
    // it into the saved window_width/window_height (see the save callback).
    // A picked size resizes the window straight away: main.cpp's main-thread
    // pump pushes the saved size onto SDL, so no "(restart)" here.
    // Patch 0020 lets long enum lists wrap within the options column.
    std::vector<recomp::config::ConfigOptionEnumOption> window_preset_options;
    for (const auto& preset : kWindowPresets) {
        const std::string preset_key = std::to_string(preset.width) + "x" + std::to_string(preset.height);
        window_preset_options.emplace_back(preset.value, preset_key, preset_key);
    }
    window_preset_options.emplace_back(kWindowPresetCustom, "Custom", "Custom");
    graphics.add_enum_option("window_size", "Window size",
        "Size of the game window. In fullscreen, the new size is used when you leave fullscreen.",
        window_preset_options,
        window_preset_from_size(port::window_size().width, port::window_size().height));
    std::vector<recomp::config::ConfigOptionEnumOption> preset_options{{kKeepGraphicsChoices, "Keep", "My settings"}};
    for (const auto& preset : graphics_presets()) preset_options.emplace_back(preset.value, preset.key, preset.name);
    graphics.add_enum_option("performance_preset", "Graphics preset",
        "Changes many settings at once. You can review every change before it is made.<br/><br/>"
        "Authentic 1997: the N64 game as it was.<br/><br/>"
        "Low hardware: for a PC that runs the game slowly.<br/><br/>"
        "Modern 2026: sharp and smooth, with new light, effects and camera.<br/><br/>"
        "Ultra: everything, for a fast graphics card.",
        preset_options, kKeepGraphicsChoices);
    // The renderer fields are staged with the page. The save callback reads the
    // committed preset for the rest; Discard restores Keep first.
    graphics.add_option_change_callback("performance_preset", [](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (context != OptionChangeContext::Temporary) return;
        for (const auto& preset : graphics_presets()) {
            if (preset.value != std::get<uint32_t>(value)) continue;
            open_preset_review_prompt(preset.question, review_text(preset),
                [preset] { stage_preset(recompui::config::get_graphics_config(), preset); },
                [] { recompui::config::get_graphics_config().update_option_value("performance_preset", kKeepGraphicsChoices); });
        }
    });
    named_choice(graphics, "dynamic_resolution", "Dynamic resolution",
        "Lowers the resolution for a moment when the graphics card is too slow for the frame rate, and raises it again later. "
        "It never goes above your Resolution or below twice the original.",
        port::Choice::DynamicResolution);
    named_choice(graphics, "performance_overlay", "Performance display",
        "Shows the frames per second at the bottom of the screen. Detailed adds the time that each picture takes and its resolution.",
        port::Choice::PerformanceOverlay);
    named_choice(graphics, "car_reflections", "Car reflections",
        "How strongly paint, windows and wheels reflect the sky and the sun in a race. Off is the original game.",
        port::Choice::CarReflections);
    named_choice(graphics, "post_bloom", "Glow",
        "Makes brake lights, sparks and very bright areas glow in a race. Off is the original game.", port::Choice::Bloom);
    named_choice(graphics, "post_tonemap", "Colours",
        "How the race picture is coloured. Filmic has deep shadows and soft highlights, like a film camera. Vibrant has more colour and contrast. Original is the original game.",
        port::Choice::ToneMap);
    percent(graphics, "post_motion_blur", "Speed blur",
        "Blurs the edges of the picture as you go faster. The road ahead and your car stay sharp. 0% is the original game.",
        port::post_motion_blur(), 0, 100, port::set_post_motion_blur);
    boolean(graphics, "post_vignette", "Darker corners",
        "Darkens the corners of the race picture a little. Off is the original game.",
        port::post_vignette(), port::set_post_vignette);
    boolean(graphics, "hdr", "HDR output (experimental)",
        "Makes bright areas such as the sky and lights stand out on an HDR screen. "
        "Turn on HDR in your system's display settings first. "
        "Nothing changes if the game cannot use HDR on this screen.",
        port::hdr(), port::set_hdr);
    percent(graphics, "hdr_highlights", "HDR highlights",
        "How much brighter than normal white the brightest areas get. 0% keeps the usual look.",
        port::hdr_highlights(), 0, 100, port::set_hdr_highlights);
    number(graphics, "hdr_paper_white", "HDR normal brightness",
        "Brightness of the menus and of normal white, in nits. Raise it if the picture looks dim.",
        port::hdr_paper_white(), 80, 500, 10, 0, port::set_hdr_paper_white);
    std::vector<recomp::config::ConfigOptionEnumOption> hdr_peaks;
    for (const int nits : port::kHdrPeakChoices) {
        const std::string label = nits == 0 ? "Auto" : std::to_string(nits);
        hdr_peaks.emplace_back(uint32_t(nits), label, label);
    }
    choice(graphics, "hdr_peak_brightness", "HDR peak brightness",
        "The brightest your screen can go, in nits. Auto uses what the screen reports, or 600 if it reports nothing.",
        hdr_peaks, uint32_t(port::hdr_peak_brightness()),
        [](uint32_t nits) { port::set_hdr_peak_brightness(int(nits)); });
#if defined(__ANDROID__)
    // The Android swap chain has no HDR path.
    for (const char* id : {"hdr", "hdr_highlights", "hdr_paper_white", "hdr_peak_brightness"})
        graphics.update_option_hidden(id, true);
#else
    for (const char* id : {"hdr_highlights", "hdr_paper_white", "hdr_peak_brightness"})
        graphics.add_option_hidden_dependency(id, "hdr", false);
#endif
    // Registered last: seed_graphics reads the window_size schema entry, so the
    // load callback must not run before the option exists.
    graphics.set_load_callback(seed_graphics);
    graphics.add_string_option("texture_dump", "Texture dump folder", "For texture pack authors. The game saves its textures to this folder. Leave blank to turn it off. Restart the game after changing it. To use a texture pack, open the Mods tab.", port::texture_dump_dir());
    settings::set_tab_layout("graphics", {"How the game looks and how fast it runs. If it runs slowly, start with Graphics preset.<br/><br/>Choose Apply to save your changes.", {
        {"", {{"performance_preset"}}},
        {"Display", {{"wm_option", "Window mode"}, {"window_size"}, {"ar_option", "Aspect ratio"},
                     {"hr_option", "HUD position"}, {"performance_overlay"}}},
        {"Quality", {{"res_option"}, {"dynamic_resolution"}, {"msaa_option", "Anti-aliasing"},
                     {"rr_option", "Frame rate"}, {"rr_manual_value", "Frame rate limit"}, {"car_reflections"}}},
        {"Post-processing", {{"post_bloom"}, {"post_tonemap"}, {"post_motion_blur"}, {"post_vignette"}}},
#if !defined(__ANDROID__)
        {"HDR", {{"hdr"}, {"hdr_highlights"}, {"hdr_paper_white"}, {"hdr_peak_brightness"}}},
#endif
        {"advanced settings", {{"ds_option", "Supersampling"}, {"hpfb_option", "High-precision colour"},
                               {"api_option"}, {"texture_dump"}}, true},
    }});
    graphics.set_save_callback([] {
        apply_graphics();
        auto& page = recompui::config::get_graphics_config();
        // The other tabs save at once. Publish a preset's part of them only now, so
        // Discard also cancels it. That includes ray-traced shadows on the Debug tab.
        apply_staged_preset(std::get<uint32_t>(page.get_option_value("performance_preset")));
        // The window-size picker resolves at Apply time. Custom (or an unknown
        // value) keeps the live size, so a discarded pick or an unrelated save
        // never clobbers a size the player set by hand.
        const uint32_t picked_preset = std::get<uint32_t>(page.get_option_value("window_size"));
        lambo::config::WindowSize size = lambo::config::window_size();
        for (const auto& preset : kWindowPresets) {
            if (preset.value == picked_preset) {
                size = {preset.width, preset.height};
                break;
            }
        }
        lambo::config::set_window_size(size);
        lambo::config::set_texture_dump_dir(std::get<std::string>(page.get_option_value("texture_dump")));
        // Seed after every field has been published so Apply leaves the UI
        // and the port snapshot in agreement with the saved values.
        seed_graphics();
    });

    auto& enhancements = settings::create_config_tab("Enhancements", "enhancements", false);
    enhancements.external_storage = true;
    // Races
    number(enhancements, "race_cars", "Cars per race",
        "Total cars, including you, in single-player races. Starts with your next race or championship. The original game has 6.",
        double(port::race_cars()), 2, 16, 1, 0, [](double cars) { port::set_race_cars(int(cars)); });
    named_choice(enhancements, "ai_pace_mode", "Computer drivers",
        "How the computer cars race you.<br/><br/>"
        "Fair: every driver has one pace for the whole race, and the same car physics as you. Nobody waits for you, and nobody gets extra grip or power to catch you.<br/><br/>"
        "Rivals: as Fair, but the cars stay closer together. They push a little harder behind you and ease off a little in front.<br/><br/>"
        "Original: the drivers of the N64 game. They slow down when they lead and speed up when they fall behind.",
        port::Choice::AiPaceMode);
    number(enhancements, "ai_skill", "Driver skill",
        "How good the Fair and Rivals drivers are. Higher means faster corners and fewer mistakes. 100% is a normal driver of the level you choose, Novice or Expert.",
        double(port::number(port::Number::AiSkill)), port::number_range(port::Number::AiSkill).least,
        port::number_range(port::Number::AiSkill).most, 5, 0, [](double skill) { port::set_number(port::Number::AiSkill, int(skill)); });
    enhancements.add_option_hidden_dependency("ai_skill", "ai_pace_mode", 0u);
    named_choice(enhancements, "slipstream", "Slipstream",
        "Above 150 km/h a car close behind another one meets less wind, so it can catch up and pass. Works for you and for the computer cars. Off is the original game.",
        port::Choice::Slipstream);
    named_choice(enhancements, "grid_order", "Starting grid",
        "Original: you start at the back.<br/><br/>Random: every car gets a random place.<br/><br/>Reverse: you start in front, and the fastest cars start at the back.<br/><br/>Starts with your next race.",
        port::Choice::GridOrder);
    named_choice(enhancements, "reverse_circuits", "Reverse circuits",
        "Drive the six circuits the other way.<br/><br/>Always open: choose DIRECTION in every race setup menu.<br/><br/>Win them: the original game. They open when you win the championship.",
        port::Choice::ReverseCircuits);
    named_choice(enhancements, "mirrored", "Mirrored circuits",
        "Left becomes right on every circuit, with its own lap records. Words and numbers stay readable. Starts with your next race.",
        port::Choice::Mirrored);
    named_choice(enhancements, "time_trial_ghost", "Ghost car",
        "In Time Trial, a see-through car drives an earlier lap. You cannot touch it.<br/><br/>"
        "Best lap: your own fastest lap of this course. A faster lap takes its place at once.<br/><br/>"
        "Chosen: the lap you picked on the Ghosts page, which can be a friend's.<br/><br/>"
        "Your laps are saved either way. Starts with your next race.",
        port::Choice::TimeTrialGhost);
    named_choice(enhancements, "race_replay", "Replay and photo mode",
        "Adds Watch replay and Photo mode to the pause menu. You can also watch the race again when it is over.<br/><br/>"
        "Pictures are saved in the screenshots folder, next to your settings.<br/><br/>"
        "The port remembers the last ten minutes of a race. Turn this on before the race starts.",
        port::Choice::RaceReplay);
    boolean(enhancements, "automatic_pit_stops", "Automatic pit stops",
        "Refuel and change tyres for you. You still drive into the pits yourself.",
        port::automatic_pit_stops(), port::set_automatic_pit_stops);
    choice(enhancements, "arcade_time_bonus", "Arcade time bonus",
        "Extra time added at each Arcade checkpoint. Original is the original game. "
        "+2 sec adds 2 seconds, +4 sec adds 4 seconds.",
        {{uint32_t(port::ArcadeTimeBonus::Hard), "Original"},
         {uint32_t(port::ArcadeTimeBonus::Moderate), "+2 sec"},
         {uint32_t(port::ArcadeTimeBonus::Easy), "+4 sec"}},
        uint32_t(port::arcade_time_bonus()),
        [](uint32_t value) { port::set_arcade_time_bonus(port::ArcadeTimeBonus(value)); });

    // Physics
    choice(enhancements, "native_tick_rate", "Game rate",
        "How often a race reads your controls, moves the cars and draws a picture.<br/><br/>"
        "Original: 30 times a second, as on the N64.<br/><br/>"
        "60 Hz: your car answers sooner, and every picture is a real one.<br/><br/>"
        "120 Hz: as 60 Hz, with controls and cars twice as often again. It needs a faster computer.<br/><br/>"
        "Clocks, computer drivers and the speed of the race stay the same. Each rate has its own lap records.",
        {{30u, "Original"}, {60u, "60 Hz"}, {120u, "120 Hz"}}, uint32_t(port::native_tick_rate()),
        [](uint32_t hertz) { port::set_native_tick_rate(int(hertz)); });
    std::vector<recomp::config::ConfigOptionEnumOption> physics_rates;
    for (const int hertz : port::kPhysicsRates) physics_rates.emplace_back(uint32_t(hertz), std::to_string(hertz) + " Hz");
    choice(enhancements, "physics_rate", "Physics rate (experimental)",
        "How often the game works out how the cars move. Higher rates work out the tires in finer steps. Lap times stay about the same, but slides can differ. 30 Hz is the original game.",
        physics_rates, uint32_t(port::physics_rate()),
        [](uint32_t hertz) { port::set_physics_rate(int(hertz)); });
    choice(enhancements, "handling", "Handling",
        "How your car drives. Computer cars do not change.<br/><br/>"
        "Original: as on the N64.<br/><br/>"
        "More grip: your tyres hold 15% better.<br/><br/>"
        "Loose: your tyres hold 15% worse, so the car slides more.",
        {{uint32_t(port::Handling::Original), "Original"}, {uint32_t(port::Handling::Grip), "More grip"},
         {uint32_t(port::Handling::Loose), "Loose"}}, uint32_t(port::handling()),
        [](uint32_t value) { port::set_handling(port::Handling(value)); });
    boolean(enhancements, "glancing_walls", "Softer walls",
        "Your car slides along walls and loses less speed. Off is the original game.",
        port::glancing_walls(), port::set_glancing_walls);

    named_choice(enhancements, "showroom", "Car select",
        "Modern shows the car on a turntable in a lit hall, with its figures. Turn the camera with the direction buttons or the mouse, "
        "and rev the engine with the accelerator button.",
        port::Choice::Showroom);
    named_choice(enhancements, "quick_restart", "Quick restart",
        "Adds RESTART to the pause menu of every race and RACE AGAIN to the results of a single race. "
        "On a keyboard, a shortcut restarts at once. "
        "In the original game only a championship race has RESTART.",
        port::Choice::QuickRestart);

    // Camera
    percent(enhancements, "camera_distance", "Distance",
        "How far the camera sits behind the car. 100% is the original game.",
        port::camera_distance_scale(), 20, 300, port::set_camera_distance_scale);
    percent(enhancements, "camera_height", "Height",
        "How high the camera sits above the road. Lower feels faster. 100% is the original game.",
        port::camera_height_scale(), 20, 300, port::set_camera_height_scale);
    number(enhancements, "camera_fov", "Extra field of view",
        "Degrees added to the view. Higher shows more of the track and feels faster. 0 is the original game.",
        port::camera_fov_add(), -20, 60, 1, 0, port::set_camera_fov_add);
    number(enhancements, "camera_dynamic_fov", "Speed view",
        "Degrees added to the view at top speed. The view widens as you go faster. 12 is a good start. 0 is the original game.<br/><br/>"
        "Does nothing in 3-4 player races.",
        port::camera_dynamic_fov(), 0, 20, 1, 0, port::set_camera_dynamic_fov);
    boolean(enhancements, "camera_chase_dynamics", "Camera follows the car's weight",
        "The camera falls back when you accelerate, closes up when you brake, and leans in corners. Off is the original game.",
        port::camera_chase_dynamics(), port::set_camera_chase_dynamics);
    percent(enhancements, "camera_shake_strength", "Camera shake",
        "Shake from kerbs, rough ground, landings and walls. 0% is the original game.",
        port::camera_shake_strength(), 0, 100, port::set_camera_shake_strength);
    boolean(enhancements, "camera_extra_views", "Hood and bumper views",
        "Adds two low views to the ones the view button steps through. They come after the wide view.",
        port::camera_extra_views(), port::set_camera_extra_views);
    named_choice(enhancements, "rear_view_mirror", "Rear-view mirror",
        "A mirror at the top of the screen in the cockpit, hood and bumper views. It shows the road and the cars behind you.<br/><br/>"
        "Only in races for one player.",
        port::Choice::RearViewMirror);

    // Scenery
    const std::string custom_note = "<br/><br/>Custom: your own value from graphics.json.";
    const auto startup_circuits = saved_circuits();
    const bool custom_circuits = is_custom(startup_circuits);
    std::vector<recomp::config::ConfigOptionEnumOption> track_details{
        {TrackDetail::Original, "Original"}, {TrackDetail::Enhanced, "Enhanced"}, {TrackDetail::Maximum, "Maximum"}};
    if (custom_circuits) track_details.emplace_back(TrackDetail::Custom, "Custom");
    choice(enhancements, "track_detail", "Track detail",
        "How much of the track is drawn.<br/><br/>"
        "Original: as on the N64, with scenery popping in.<br/><br/>"
        "Enhanced (recommended): less pop-in. Circuits 4-6 keep some of their original limits, because drawing everything there can show the backs of buildings.<br/><br/>"
        "Maximum: draw every circuit in full." + (custom_circuits ? custom_note : ""),
        track_details, uint32_t(track_detail()),
        [startup_circuits](uint32_t value) { set_track_detail(TrackDetail(value), startup_circuits); });
    std::vector<recomp::config::ConfigOptionEnumOption> draw_distances;
    for (const auto& preset : kDrawDistances) draw_distances.emplace_back(preset.value, preset.key, preset.name);
    const double startup_distance = port::global_draw_distance();
    const bool custom_distance = draw_distance_choice() == kDrawDistanceCustom;
    if (custom_distance) draw_distances.emplace_back(kDrawDistanceCustom, "Custom");
    choice(enhancements, "draw_distance", "Draw distance",
        "How far ahead scenery appears. Far is recommended. Unlimited can show distant pieces of track floating in the air." +
            (custom_distance ? custom_note : ""),
        draw_distances, draw_distance_choice(),
        [startup_distance](uint32_t value) { set_draw_distance_choice(value, startup_distance); });
    // The game keeps its own distances while Track detail is Original.
    enhancements.add_option_hidden_dependency("draw_distance", "track_detail", TrackDetail::Original);
    percent(enhancements, "fog_scale", "Fog",
        "How thick the fog is. 0% removes it. 100% is the original game.",
        port::global_fog_scale(), 0, 200, port::set_global_fog_scale);

    // On screen
    named_choice(enhancements, "hud_style", "Race display",
        "What you see on top of the race.<br/><br/>"
        "Modern: rev counter with shift lights, track map, lap times with the gap to your best lap, the running order, and a radar for cars close beside you.<br/><br/>"
        "Minimal: speed, gear, position and lap only.<br/><br/>"
        "Hidden: nothing but the countdown, warnings, pit stops and the pause menu.<br/><br/>"
        "Original: the display of the N64 game.",
        port::Choice::HudStyle);
    boolean(enhancements, "car_select_info", "Car details on car select",
        "Show each car's name, power, top speed and acceleration when choosing a car.",
        port::car_select_info(), port::set_car_select_info);
    boolean(enhancements, "tire_display", "Tyre condition display",
        "Show a small car during races with pit stops. Each tyre goes from green to yellow to red as it wears. Red means it is time for a pit stop.",
        port::tire_display(), port::set_tire_display);
    boolean(enhancements, "remove_blue_hud_bar", "Hide blue HUD bar",
        "Hide the decorative blue strip shown during races.",
        port::remove_blue_hud_bar(), port::set_remove_blue_hud_bar);

    named_choice(enhancements, "modern_vfx", "Smoke, sparks and flames",
        "Modern: soft tyre smoke and dust, sparks when a car scrapes a wall, flames from the exhaust and tyre marks that stay. "
        "Original: the smoke and tyre marks of the N64 game.",
        port::Choice::ModernVfx);
    percent(enhancements, "wdc_scenery_brightness", "World Driver Championship brightness",
        "How bright the scenery is on imported World Driver Championship tracks. "
        "0% looks like that game. 100% looks like that game with its gamma option on. Cars and the HUD stay the same.",
        port::wdc_scenery_brightness(), 0, 100, port::set_wdc_scenery_brightness);

    // Weather and time of day
    named_choice(enhancements, "weather", "Weather and time of day",
        "The weather of every race.<br/><br/>"
        "Sunset: a low sun, an evening sky and warm light.<br/><br/>"
        "Night: a dark sky, and headlights on every car.<br/><br/>"
        "Wet and Wet night: rain and spray. Computer drivers brake earlier.<br/><br/>"
        "Changing: starts by day, goes through a sunset and ends at night.<br/><br/>"
        "Original: the weather of the N64 game.",
        port::Choice::Weather);
    named_choice(enhancements, "rain_style", "Rain",
        "Modern: fine streaks, ripples and drops on the camera. Retro: the look of the Japanese N64 game. Off: a wet race without falling rain.",
        port::Choice::RainStyle);
    percent(enhancements, "rain_amount", "Rain amount", "How hard it rains.", port::rain_amount(), 10, 100, port::set_rain_amount);
    boolean(enhancements, "rain_droplets", "Rain on the camera", "Show drops and streaks on the camera.",
        port::rain_droplets(), port::set_rain_droplets);
    for (int round = 0; round < lambo::weather::kRounds; ++round)
        named_choice(enhancements, weather_round_id(round), "Round " + std::to_string(round + 1),
            "The weather of this championship round. Same: the weather you chose for every race.", port::weather_round(round));
    std::vector<recompui::config::OptionLayout> weather_rounds;
    for (int round = 0; round < lambo::weather::kRounds; ++round) weather_rounds.push_back({weather_round_id(round)});

    // Sound
    const auto volume = [&](const char* id, const char* name, const char* description, port::Volume which) {
        percent(enhancements, id, name, description, port::volume(which), 0, 100, [which](double share) { port::set_volume(which, share); });
    };
    volume("main_volume", "Main volume", "Everything you hear in the game. The game's own volume settings work on top of this one.", port::Volume::Main);
    volume("music_volume", "Music volume", "The game's songs, or your own music.", port::Volume::Music);
    volume("engine_volume", "Engine volume", "The detailed engine sound.", port::Volume::Engine);
    volume("environment_volume", "Tyre and wind volume", "The sounds that Tyres, wind and road adds.", port::Volume::Environment);
    named_choice(enhancements, "environment_sounds", "Tyres, wind and road",
        "Hear the wind at speed, the road and its kerbs, tyres that lose their grip, and water on a wet road. "
        "Off is the original game.",
        port::Choice::EnvironmentSounds);
    named_choice(enhancements, "tunnel_echo", "Tunnel echo", "Engines and tyres echo in tunnels. Off is the original game.", port::Choice::TunnelEcho);
    named_choice(enhancements, "exhaust_pops", "Exhaust pops",
        "The exhaust cracks when you lift off at high engine speed. Needs the detailed engine sound. Off is the original game.", port::Choice::ExhaustPops);
    named_choice(enhancements, "custom_music", "Your own music",
        "Plays your music files in place of the game's songs. Put them in the folder called music beside the settings file. "
        "Without files, the game's songs play.",
        port::Choice::CustomMusic);
    named_choice(enhancements, "engine_sound", "Engine sound",
        "Detailed: engines that follow the engine speed and the pedal. Original: the engines of the N64 game. Restart the game after changing it.",
        port::Choice::EngineSound);

    // Split screen
    boolean(enhancements, "fog_match", "Clearer fog in 3-4 player races",
        "Use the lighter single-player fog. The original game uses thick fog here.",
        port::widescreen_fog_match(), port::set_widescreen_fog_match);
    boolean(enhancements, "sky_match", "Sky in 3-4 player races",
        "Draw the sky. The original game leaves it out here.",
        port::widescreen_sky_match(), port::set_widescreen_sky_match);
    settings::set_tab_layout("enhancements", {"Extras that go beyond the original game.<br/><br/>Changes are saved straight away.", {
        {"Races", {{"race_cars"}, {"ai_pace_mode"}, {"ai_skill"}, {"slipstream"}, {"grid_order"}, {"reverse_circuits"}, {"mirrored"}, {"automatic_pit_stops"}, {"arcade_time_bonus"}, {"quick_restart"}, {"time_trial_ghost"}, {"race_replay"}}},
        {"Physics", {{"native_tick_rate"}, {"physics_rate"}, {"handling"}, {"glancing_walls"}}},
        {"Camera", {{"camera_distance"}, {"camera_height"}, {"camera_fov"}, {"camera_dynamic_fov"}, {"camera_chase_dynamics"},
                    {"camera_shake_strength"}, {"camera_extra_views"}, {"rear_view_mirror"}}},
        {"Scenery and effects", {{"track_detail"}, {"draw_distance"}, {"fog_scale"}, {"modern_vfx"}, {"wdc_scenery_brightness"}}},
        {"Weather and time of day", {{"weather"}, {"rain_style"}, {"rain_amount"}, {"rain_droplets"}}},
        {"Sound", {{"main_volume"}, {"music_volume"}, {"engine_volume"}, {"environment_volume"}, {"engine_sound"}, {"exhaust_pops"},
                   {"environment_sounds"}, {"tunnel_echo"}, {"custom_music"}}},
        {"On screen", {{"hud_style"}, {"showroom"}, {"car_select_info"}, {"tire_display"}, {"remove_blue_hud_bar"}}},
        {"championship weather", weather_rounds, true},
        {"split-screen settings", {{"fog_match"}, {"sky_match"}}, true},
    }});

    // Tabs appear in registration order. Keep Driving beside Controls and
    // complete each config before registering the next (references invalidate).
    settings::create_controls_tab();
    create_frontend_driving_settings();

    auto& cheats = settings::create_config_tab("Cheats", "cheats", false);
    cheats.external_storage = true; // Session-only: never restore cheats on launch.
    for (const auto& entry : lambo::cheats::catalog) {
        boolean(cheats, entry.id, entry.name, entry.description, lambo::cheats::enabled(entry.cheat),
            [cheat = entry.cheat](bool value) { lambo::cheats::set_enabled(cheat, value); });
    }

    create_mods_tab();

    // Diagnostic options, kept out of the player-facing Graphics page. The port
    // still owns the graphics.json key, so the tab borrows the schema only.
    auto& debug = settings::create_config_tab("Debug", "debug", false);
    debug.external_storage = true;
    boolean(debug, "developer_mode", "Developer overlay",
        "Show the renderer's developer tools. Restart the game after changing it.",
        port::developer_mode(), port::set_developer_mode);

    // Ray-traced sun shadows are pre-alpha: expect bugs, missing or wrong
    // shadows, and lighting that does not match the rest of the scene. They sit
    // on the diagnostic tab rather than Enhancements so a player does not read
    // them as a finished feature. Moving them changes no saved value: the
    // graphics.json keys above still belong to the port.
    boolean(debug, "rt_shadows", "Ray-traced shadows (pre-alpha)",
        "Pre-alpha: expect bugs and lighting issues at this stage. "
        "Replaces the car's shadow with sunlight shadows from the car and solid scenery. "
        "Needs DirectX 12 and a graphics card with ray tracing. "
        "Works with every car on all six circuits in one-player races. Other scenes keep the original shadow. "
        "If it cannot run, a one-time message explains why.",
        port::rt_shadows(), set_rt_shadows_with_feedback);
    // Each row's description is read on its own, so the warning repeats here
    // rather than relying on the toggle above.
    choice(debug, "rt_shadow_rays", "Shadow quality",
        "Pre-alpha: expect bugs and lighting issues. "
        "Rays per pixel for soft shadow edges. More rays look smoother and cost more.",
        {{4, "Rays4", "Low (4 rays)"}, {8, "Rays8", "Medium (8 rays)"}, {16, "Rays16", "High (16 rays)"}},
        uint32_t(port::rt_shadow_rays()), [](uint32_t rays) { port::set_rt_shadow_rays(int(rays)); });
    number(debug, "rt_shadow_softness", "Shadow softness (degrees)",
        "Pre-alpha: expect bugs and lighting issues. Size of the sun. 0 gives hard shadow edges.",
        port::rt_shadow_softness(), 0, 5, .25, 2, port::set_rt_shadow_softness);
    for (const char* id : {"rt_shadow_rays", "rt_shadow_softness"})
        debug.add_option_hidden_dependency(id, "rt_shadows", false);
    apply_prompt_icon_style();
    refresh_prompt_descriptions();
}
}
