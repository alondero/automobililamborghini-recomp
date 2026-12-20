#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "lambo_config.h"
#include "lambo_settings_revision.h"
#include "lambo_frontend_settings.h"
#include "lambo_cheats.h"
#include "lambo_player_name.h"
#include "lambo_rt_shadow_feedback.h"
#include "lambo_frontend_input.h"
#include "lambo_settings_prompts.h"
#include "recompui/config.h"

namespace lambo::ui {
namespace {
using recomp::config::Config;
using recomp::config::ConfigValueVariant;
using recomp::config::OptionChangeContext;
using namespace ultramodern::renderer;
GraphicsConfig seeded_graphics;
constexpr uint32_t kKeepGraphicsChoices = 0;
constexpr uint32_t kLowHardwarePreset = 1;

// Common desktop resolutions for the windowed-mode size picker (16:9 plus
// legacy 16:10/4:3 favourites). The resolved size stays in graphics.json
// (window_width/window_height) exactly as before; the picker only writes it.
struct WindowPreset { uint32_t value; int width; int height; };
constexpr WindowPreset kWindowPresets[] = {
    {0, 640, 360}, {1, 1280, 720}, {2, 1600, 900}, {3, 1920, 1080},
    {4, 2560, 1440}, {5, 3840, 2160}, {6, 1280, 800}, {7, 1920, 1200},
    {8, 1280, 960}, {9, 1600, 1200}, {10, 1920, 1440},
};
constexpr uint32_t kWindowPresetCustom = uint32_t(std::size(kWindowPresets));

// The picker stores its disabled state by schema index but the save path and
// the seed both match on value, so the two must stay aligned.
constexpr bool window_preset_values_match_positions() {
    for (size_t i = 0; i < std::size(kWindowPresets); ++i) {
        if (kWindowPresets[i].value != i) return false;
    }
    return true;
}
static_assert(window_preset_values_match_positions(),
    "a window preset value no longer matches its position in kWindowPresets");

uint32_t window_preset_from_size(int width, int height) {
    for (const auto& preset : kWindowPresets) {
        if (preset.width == width && preset.height == height) return preset.value;
    }
    return kWindowPresetCustom;
}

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

void append_review_group(std::string& text, std::string_view tab, const std::vector<std::string_view>& changes) {
    if (changes.empty()) return;
    text += tab;
    text += ":\n";
    for (const auto change : changes) {
        text += "- ";
        text += change;
        text += "\n";
    }
    text += "\n";
}

// Keep these review rows aligned with the renderer updates below and the
// cross-tab setters in the Graphics save callback.
std::string low_hardware_review_text() {
    const std::vector<std::string_view> graphics_changes{
        "Resolution = 2x original",
        "Supersampling = Off (1x)",
        "Anti-aliasing = None",
        "Frame rate = Original",
        "Colour precision = standard",
    };
    const std::vector<std::string_view> enhancement_changes{
        "Track geometry: all circuits = Off",
        "Draw distance = 1.0",
        "Match multiplayer fog to single player = Off",
        "Show sky in 3-4 player races = Off",
    };
    const std::vector<std::string_view> debug_changes{
        "Ray-traced shadows = Off",
    };

    std::string text = "Review what this preset changes:\n\n";
    append_review_group(text, "Graphics", graphics_changes);
    append_review_group(text, "Enhancements when Graphics Apply runs", enhancement_changes);
    append_review_group(text, "Debug when Graphics Apply runs", debug_changes);
    text += "Window size, camera, controller and texture-pack choices are kept. Graphics Apply saves the preset; Discard cancels it. Launch-time environment overrides still take priority.";
    return text;
}

void sync_value(Config& page, const std::string& id, ConfigValueVariant value) {
    if (page.get_option_value(id) == value) return;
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

void boolean(Config& page, const std::string& id, const std::string& label,
             bool initial, std::function<void(bool)> setter) {
    page.add_bool_option(id, label, "", initial);
    page.add_option_change_callback(id, [setter](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (context == OptionChangeContext::Permanent) setter(std::get<bool>(value));
    });
}

void number(Config& page, const std::string& id, const std::string& label,
            double initial, double min, double max, double step, std::function<void(double)> setter) {
    page.add_number_option(id, label, "", min, max, step, 2, false, initial);
    page.add_option_change_callback(id, [setter](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (context == OptionChangeContext::Permanent) setter(std::get<double>(value));
    });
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
        if (context == OptionChangeContext::Permanent) {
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
    static bool had_pending_edit = false;
    const uint64_t revision = lambo::settings::revision();
    auto& graphics = recompui::config::get_graphics_config();
    auto& general = recompui::config::get_general_config();
    const bool pending_edit = graphics.is_dirty() || general.is_dirty();
    if (!force && revision == refreshed_revision && !pending_edit && !had_pending_edit) return false;
    // Check again after an edit ends even when no setter ran (Discard), since
    // an external update may have been held back while the page was dirty.
    had_pending_edit = pending_edit;
    refreshed_revision = revision;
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
    sync_value(enhancements, "no_lod", port::no_lod());
    sync_value(enhancements, "race_cars", double(port::race_cars()));
    sync_value(enhancements, "automatic_pit_stops", port::automatic_pit_stops());
    sync_value(enhancements, "remove_blue_hud_bar", port::remove_blue_hud_bar());
    sync_value(enhancements, "car_select_info", port::car_select_info());
    sync_value(enhancements, "slip_rumble", port::slip_rumble());
    sync_value(enhancements, "menu_stick_sensitivity", port::menu_stick_sensitivity());
    for (int i = 0; i < 6; ++i) sync_value(enhancements, "circuit_" + std::to_string(i + 1), port::no_lod_circuit(i));
    sync_value(enhancements, "draw_distance", port::global_draw_distance());
    sync_value(enhancements, "fog_scale", port::global_fog_scale());
    sync_value(enhancements, "camera_distance", port::camera_distance_scale());
    sync_value(enhancements, "camera_height", port::camera_height_scale());
    sync_value(enhancements, "camera_fov", port::camera_fov_add());
    // Refreshed only while the option is clean, so a Championship save can
    // appear in the page without replacing a text edit still being typed.
    if (!option_pending_edit(general, "name")) {
        sync_value(general, "name", lambo::player::saved_name());
        update_player_name_validation_description(std::get<std::string>(general.get_temp_option_value("name")));
    }
    sync_value(general, "show_launcher", port::show_launcher());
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
        // save_config() re-applies every option, so publish only a real change.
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
    boolean(general, "show_launcher", "Show launcher at startup", port::show_launcher(), port::set_show_launcher);
    auto& graphics = settings::create_graphics_tab();
    // The port remains the single owner of graphics.json, including unknown keys,
    // environment overrides, enhancement values and restart-only API changes.
    graphics.external_storage = true;
    graphics.update_option_description("api_option", "Graphics backend. Changes take effect after restarting the application.");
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
        "Windowed size, applied with the Apply button. The window resizes straight away; in fullscreen the new size is used when you leave fullscreen. Pick a common resolution; a size typed directly into graphics.json shows as Custom and is kept unless you pick a preset.",
        window_preset_options,
        window_preset_from_size(port::window_size().width, port::window_size().height));
    graphics.add_enum_option("performance_preset", "Graphics preset",
        "Low hardware opens a review of the Graphics, Enhancements and Debug values it changes. Apply preset stages the renderer choices. Graphics Apply saves the reviewed preset, and Discard cancels it. Cancel leaves current choices unchanged. Other options can still be adjusted before Apply.",
        {{kKeepGraphicsChoices, "Keep", "Keep current choices"},
         {kLowHardwarePreset, "LowHardware", "Low hardware"}}, kKeepGraphicsChoices);
    // Stage the extra 1x supersampling choice with the renderer fields. The
    // save callback reads the committed preset; Discard restores Keep first.
    graphics.add_option_change_callback("performance_preset", [](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (context != OptionChangeContext::Temporary || std::get<uint32_t>(value) != kLowHardwarePreset) return;
        open_low_hardware_review_prompt(
            low_hardware_review_text(),
            [] {
                auto& page = recompui::config::get_graphics_config();
                page.update_option_value("res_option", uint32_t(Resolution::Original2x));
                page.update_option_value("ds_option", port::kDsMultiplier1x);
                page.update_option_value("msaa_option", uint32_t(Antialiasing::None));
                page.update_option_value("rr_option", uint32_t(RefreshRate::Original));
                page.update_option_value("hpfb_option", uint32_t(HighPrecisionFramebuffer::Off));
            },
            [] {
                recompui::config::get_graphics_config().update_option_value("performance_preset", kKeepGraphicsChoices);
            });
    });
    // Registered last: seed_graphics reads the window_size schema entry, so the
    // load callback must not run before the option exists.
    graphics.set_load_callback(seed_graphics);
    graphics.add_string_option("texture_dump", "Texture dump directory (restart)", "Destination for dumped textures. Leave blank to disable. Texture packs are installed and enabled in the Mods tab.", port::texture_dump_dir());
    graphics.set_save_callback([] {
        apply_graphics();
        auto& page = recompui::config::get_graphics_config();
        if (std::get<uint32_t>(page.get_option_value("performance_preset")) == kLowHardwarePreset) {
            // Enhancement tabs are live. Publish these only when Graphics is
            // applied so Discard also cancels this part of the preset. The last
            // one is a Debug tab option: the preset still switches ray-traced
            // shadows off, because the low-hardware image leaves no room for them.
            lambo::config::set_no_lod(false);
            lambo::config::set_global_draw_distance(1.0);
            lambo::config::set_widescreen_fog_match(false);
            lambo::config::set_widescreen_sky_match(false);
            lambo::config::set_rt_shadows(false);
        }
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
    boolean(enhancements, "remove_blue_hud_bar", "Remove blue bar from HUD", port::remove_blue_hud_bar(), port::set_remove_blue_hud_bar);
    enhancements.update_option_description("remove_blue_hud_bar", "Hide the decorative blue strip during races. Applies immediately.");
    boolean(enhancements, "car_select_info", "Show car details on car select", port::car_select_info(), port::set_car_select_info);
    boolean(enhancements, "slip_rumble", "Slip Rumble (experimental)", port::slip_rumble(), port::set_slip_rumble);
    enhancements.update_option_description("car_select_info", "Show the car's name, power, top speed and acceleration on the car select screen. Acceleration follows the chosen difficulty. Applies immediately.");
    enhancements.add_number_option("race_cars", "Cars per race",
        "Total cars including you. Applies to the next single-player race or championship. Default: 6. Time trials and multiplayer keep their usual fields.",
        2, 16, 1, 0, false, double(port::race_cars()));
    enhancements.add_option_change_callback("race_cars", [](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (context == OptionChangeContext::Permanent) lambo::config::set_race_cars(int(std::get<double>(value)));
    });
    boolean(enhancements, "automatic_pit_stops", "Automatic pit-stops (refuelling and tyres)", port::automatic_pit_stops(), port::set_automatic_pit_stops);
    boolean(enhancements, "fog_match", "Match multiplayer fog to single player", port::widescreen_fog_match(), port::set_widescreen_fog_match);
    boolean(enhancements, "sky_match", "Show sky in 3-4 player races", port::widescreen_sky_match(), port::set_widescreen_sky_match);
    boolean(enhancements, "no_lod", "Track geometry: all circuits", port::no_lod(), port::set_no_lod);
    enhancements.update_option_description("no_lod",
        "Master switch for expanded track visibility. Turn it off to use the original geometry everywhere; the six circuit choices are inactive while off.");
    std::vector<ConfigValueVariant> geometry_master_off{false};
    for (int circuit = 0; circuit < 6; ++circuit) {
        const std::string id = "circuit_" + std::to_string(circuit + 1);
        boolean(enhancements, id, "Track geometry: circuit " + std::to_string(circuit + 1),
            port::no_lod_circuit(circuit), [circuit](bool value) { port::set_no_lod_circuit(circuit, value); });
        enhancements.update_option_description(id,
            "Use expanded track visibility on this circuit when the all-circuits control above is on. The saved choice is kept while that master switch is off.");
        enhancements.add_option_disable_dependency(id, "no_lod", geometry_master_off);
    }
    number(enhancements, "draw_distance", "Draw distance (0 = unlimited)", port::global_draw_distance(), 0, 3, .25, port::set_global_draw_distance);
    number(enhancements, "fog_scale", "Fog density", port::global_fog_scale(), 0, 2, .05, port::set_global_fog_scale);
    number(enhancements, "camera_distance", "Camera distance", port::camera_distance_scale(), .2, 3, .05, port::set_camera_distance_scale);
    number(enhancements, "camera_height", "Camera height", port::camera_height_scale(), .2, 3, .05, port::set_camera_height_scale);
    number(enhancements, "camera_fov", "Additional field of view (degrees)", port::camera_fov_add(), -20, 60, 1, port::set_camera_fov_add);
    number(enhancements, "menu_stick_sensitivity", "Menu stick sensitivity", port::menu_stick_sensitivity(), 1.0, 2.5, 0.1, port::set_menu_stick_sensitivity);

    // Tabs appear in registration order. Keep Driving beside Controls and
    // complete each config before registering the next (references invalidate).
    settings::create_controls_tab();
    create_frontend_driving_settings();

    auto& cheats = settings::create_config_tab("Cheats", "cheats", false);
    cheats.external_storage = true; // Session-only: never restore cheats on launch.
    for (const auto& entry : lambo::cheats::catalog) {
        boolean(cheats, entry.id, entry.name, lambo::cheats::enabled(entry.cheat),
            [cheat = entry.cheat](bool value) { lambo::cheats::set_enabled(cheat, value); });
        cheats.update_option_description(entry.id, entry.description);
    }

    create_mods_tab();

    // Diagnostic options, kept out of the player-facing Graphics page. The port
    // still owns the graphics.json key, so the tab borrows the schema only.
    auto& debug = settings::create_config_tab("Debug", "debug", false);
    debug.external_storage = true;
    boolean(debug, "developer_mode", "Developer mode", port::developer_mode(), port::set_developer_mode);
    debug.update_option_description("developer_mode", "RT64 developer overlay. Changes take effect after restarting the application.");

    // Ray-traced sun shadows are pre-alpha: expect bugs, missing or wrong
    // shadows, and lighting that does not match the rest of the scene. They sit
    // on the diagnostic tab rather than Enhancements so a player does not read
    // them as a finished feature. Moving them changes no saved value: the
    // graphics.json keys above still belong to the port.
    boolean(debug, "rt_shadows", "Ray-traced shadows (pre-alpha)", port::rt_shadows(), set_rt_shadows_with_feedback);
    debug.update_option_description("rt_shadows",
        "Pre-alpha: expect bugs and lighting issues at this stage. "
        "Replaces the car's shadow with sunlight shadows from the car and solid scenery. "
        "Needs DirectX 12 and a graphics card with ray tracing. "
        "Works with every car on all six circuits in one-player races. Other scenes keep the original shadow. "
        "If it cannot run, a one-time message explains why.");
    // Each row's description is read on its own, so the warning repeats here
    // rather than relying on the toggle above.
    debug.add_enum_option("rt_shadow_rays", "Shadow quality",
        "Pre-alpha: expect bugs and lighting issues. "
        "Rays per pixel for soft shadow edges. More rays look smoother and cost more.",
        {{4, "Rays4", "Low (4 rays)"}, {8, "Rays8", "Medium (8 rays)"}, {16, "Rays16", "High (16 rays)"}},
        uint32_t(port::rt_shadow_rays()));
    debug.add_option_change_callback("rt_shadow_rays", [](ConfigValueVariant value, ConfigValueVariant, OptionChangeContext context) {
        if (context == OptionChangeContext::Permanent) lambo::config::set_rt_shadow_rays(int(std::get<uint32_t>(value)));
    });
    number(debug, "rt_shadow_softness", "Shadow softness (degrees)", port::rt_shadow_softness(), 0, 5, .25, port::set_rt_shadow_softness);
    debug.update_option_description("rt_shadow_softness",
        "Pre-alpha: expect bugs and lighting issues. Size of the sun. 0 gives hard shadow edges.");
}
}
