#include "lambo_graphics_presets.h"

#include "lambo_config.h"
#include "lambo_weather.h"
#include "lambo_rt_shadow_feedback.h"
#include "lambo_setting_choices.h"

namespace lambo::ui {
namespace {

namespace port = lambo::config;
using namespace lambo::choices;
using namespace ultramodern::renderer;
using Changes = std::vector<PresetChange>;
constexpr const char* kGraphics = "Graphics";
constexpr const char* kEnhancements = "Enhancements";
constexpr const char* kDebug = "Debug";

template <typename T>
PresetChange staged(const char* option, T value, const char* label, const char* text) {
    PresetChange change{kGraphics, label, text, option, {}, {}};
    if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, double>) change.value = value;
    else change.value = uint32_t(value);
    return change;
}

// The text of a named choice is the name on its page.
PresetChange staged(const char* option, port::Choice setting, int value, const char* label) {
    return staged(option, uint32_t(value), label, port::choice_names(setting)[size_t(value)]);
}

PresetChange later(const char* tab, const char* label, const char* text, std::function<void()> apply) {
    return {tab, label, text, "", {}, std::move(apply)};
}

void add(Changes& all, Changes more) {
    for (auto& change : more) all.push_back(std::move(change));
}

Changes track(TrackDetail detail, const char* detail_name, uint32_t distance, const char* distance_name) {
    return {later(kEnhancements, "Track detail", detail_name, [detail] { set_track_detail(detail, saved_circuits()); }),
            later(kEnhancements, "Draw distance", distance_name, [distance] { port::set_global_draw_distance(kDrawDistances[distance].scale); })};
}

Changes clear_split_screen(bool on) {
    const char* text = on ? "On" : "Off";
    return {later(kEnhancements, "Clearer fog in 3-4 player races", text, [on] { port::set_widescreen_fog_match(on); }),
            later(kEnhancements, "Sky in 3-4 player races", text, [on] { port::set_widescreen_sky_match(on); })};
}

PresetChange shadows(bool on) {
    return later(kDebug, "Ray-traced shadows", on ? "On" : "Off", [on] { port::set_rt_shadows(on); });
}

// The renderer keeps normal output on a screen without HDR.
Changes hdr([[maybe_unused]] bool on) {
#if defined(__ANDROID__)
    return {};
#else
    return {staged("hdr", on, "HDR output", on ? "On, if your screen has it" : "Off")};
#endif
}

PresetChange vfx(int value) {
    return later(kEnhancements, "Smoke, sparks and flames", port::choice_names(port::Choice::ModernVfx)[size_t(value)],
                 [value] { port::set_choice(port::Choice::ModernVfx, value); });
}

Changes surroundings(int on) {
    Changes all;
    for (const auto& [name, setting] : {std::pair{"Tyres, wind and road", port::Choice::EnvironmentSounds},
                                        std::pair{"Tunnel echo", port::Choice::TunnelEcho}, std::pair{"Exhaust pops", port::Choice::ExhaustPops}})
        all.push_back(later(kEnhancements, name, port::choice_names(setting)[size_t(on)], [setting, on] { port::set_choice(setting, on); }));
    return all;
}

PresetChange showroom(int modern) {
    return later(kEnhancements, "Car select", modern ? "Modern" : "Original", [modern] { port::set_choice(port::Choice::Showroom, modern); });
}

PresetChange car_details(bool on) {
    return later(kEnhancements, "Car details on car select", on ? "On" : "Off", [on] { port::set_car_select_info(on); });
}

PresetChange quick_restart(int on) {
    return later(kEnhancements, "Quick restart", on ? "On" : "Off", [on] { port::set_choice(port::Choice::QuickRestart, on); });
}

PresetChange ghost_car(int value) {
    return later(kEnhancements, "Ghost car", port::choice_names(port::Choice::TimeTrialGhost)[size_t(value)],
                 [value] { port::set_choice(port::Choice::TimeTrialGhost, value); });
}

PresetChange replay(int on) {
    return later(kEnhancements, "Replay and photo mode", on ? "On" : "Off", [on] { port::set_choice(port::Choice::RaceReplay, on); });
}

PresetChange race_display(int value) {
    return later(kEnhancements, "Race display", port::choice_names(port::Choice::HudStyle)[size_t(value)],
                 [value] { port::set_choice(port::Choice::HudStyle, value); });
}

Changes camera(double speed_view, bool weight, double shake) {
    return {later(kEnhancements, "Speed view", speed_view > 0 ? "12" : "0", [speed_view] { port::set_camera_dynamic_fov(speed_view); }),
            later(kEnhancements, "Camera follows the car's weight", weight ? "On" : "Off", [weight] { port::set_camera_chase_dynamics(weight); }),
            later(kEnhancements, "Camera shake", shake > 0 ? "50%" : "0%", [shake] { port::set_camera_shake_strength(shake); })};
}

// Shares of the original distance and height, and degrees added to the view.
Changes camera_place(double distance, double height, double view, const char* distance_text, const char* height_text, const char* view_text) {
    return {later(kEnhancements, "Camera distance", distance_text, [distance] { port::set_camera_distance_scale(distance); }),
            later(kEnhancements, "Camera height", height_text, [height] { port::set_camera_height_scale(height); }),
            later(kEnhancements, "Field of view", view_text, [view] { port::set_camera_fov_add(view); })};
}

struct Effects { int reflections, glow, colours; double blur; const char* blur_text; bool corners; };
Changes effects(const Effects& e) {
    return {staged("car_reflections", port::Choice::CarReflections, e.reflections, "Car reflections"),
            staged("post_bloom", port::Choice::Bloom, e.glow, "Glow"),
            staged("post_tonemap", port::Choice::ToneMap, e.colours, "Colours"),
            staged("post_motion_blur", e.blur, "Speed blur", e.blur_text),
            staged("post_vignette", e.corners, "Darker corners", e.corners ? "On" : "Off")};
}
constexpr Effects kNoEffects{0, 0, 0, 0.0, "0%", false};

Changes authentic() {
    Changes all{
        staged("ar_option", AspectRatio::Original, "Aspect ratio", "Original"),
        staged("hr_option", HUDRatioMode::Original, "HUD position", "Original"),
        staged("res_option", Resolution::Original, "Resolution", "Original"),
        staged("ds_option", port::kDsMultiplier1x, "Supersampling", "Off"),
        staged("msaa_option", Antialiasing::None, "Anti-aliasing", "None"),
        staged("rr_option", RefreshRate::Original, "Frame rate", "Original"),
        staged("hpfb_option", HighPrecisionFramebuffer::Off, "High-precision colour", "Off"),
        staged("dynamic_resolution", port::Choice::DynamicResolution, 0, "Dynamic resolution"),
    };
    add(all, effects(kNoEffects));
    add(all, hdr(false));
    add(all, track(TrackDetail::Original, "Original", 0, "Original"));
    all.push_back(later(kEnhancements, "Fog", "100%", [] { port::set_global_fog_scale(1.0); }));
    all.push_back(vfx(0));
    all.push_back(later(kEnhancements, "Weather and time of day", "Original in every race", [] {
        port::set_choice(port::Choice::Weather, 0);
        for (int round = 0; round < lambo::weather::kRounds; ++round) port::set_choice(port::weather_round(round), 0);
    }));
    add(all, clear_split_screen(false));
    add(all, camera_place(1.0, 1.0, 0, "100%", "100%", "0"));
    add(all, camera(0, false, 0));
    all.push_back(later(kEnhancements, "Hood and bumper views", "Off", [] { port::set_camera_extra_views(false); }));
    all.push_back(later(kEnhancements, "Rear-view mirror", "Off", [] { port::set_choice(port::Choice::RearViewMirror, 0); }));
    all.push_back(car_details(false));
    all.push_back(later(kEnhancements, "Tyre condition display", "Off", [] { port::set_tire_display(false); }));
    all.push_back(race_display(0));
    all.push_back(later(kEnhancements, "Hide blue HUD bar", "Off", [] { port::set_remove_blue_hud_bar(false); }));
    all.push_back(later(kEnhancements, "Engine sound", "Original (after a restart)", [] { port::set_choice(port::Choice::EngineSound, 1); }));
    add(all, surroundings(0));
    all.push_back(showroom(0));
    all.push_back(quick_restart(0));
    all.push_back(ghost_car(0));
    all.push_back(replay(0));
    all.push_back(shadows(false));
    return all;
}

Changes low_hardware() {
    Changes all{
        staged("res_option", Resolution::Original2x, "Resolution", "2x original"),
        staged("ds_option", port::kDsMultiplier1x, "Supersampling", "Off"),
        staged("msaa_option", Antialiasing::None, "Anti-aliasing", "None"),
        staged("rr_option", RefreshRate::Original, "Frame rate", "Original"),
        staged("hpfb_option", HighPrecisionFramebuffer::Off, "High-precision colour", "Off"),
    };
    add(all, effects(kNoEffects));
    add(all, hdr(false));
    add(all, track(TrackDetail::Original, "Original", 0, "Original"));
    all.push_back(vfx(0));
    add(all, clear_split_screen(false));
    all.push_back(shadows(false));
    return all;
}

Changes modern(bool ultra) {
    Changes all{
        staged("ar_option", AspectRatio::Expand, "Aspect ratio", "Expand"),
        staged("hr_option", HUDRatioMode::Clamp16x9, "HUD position", "16:9"),
        staged("res_option", Resolution::Auto, "Resolution", "Auto"),
        staged("ds_option", port::kDsMultiplier1x, "Supersampling", "Off"),
        ultra ? staged("msaa_option", Antialiasing::MSAA4X, "Anti-aliasing", "4x")
              : staged("msaa_option", Antialiasing::MSAA2X, "Anti-aliasing", "2x"),
        staged("rr_option", RefreshRate::Display, "Frame rate", "Display"),
        staged("hpfb_option", HighPrecisionFramebuffer::Auto, "High-precision colour", "Auto"),
    };
    add(all, effects(ultra ? Effects{2, 3, 1, 50.0, "50%", true} : Effects{2, 2, 1, 0.0, "0%", false}));
    add(all, hdr(ultra));
    add(all, track(TrackDetail::Enhanced, "Enhanced", 1, "Far"));
    all.push_back(vfx(1));
    add(all, clear_split_screen(true));
    // Low and close behind the car, with a wide view.
    add(all, camera_place(0.4, 0.7, 25, "40%", "70%", "25"));
    add(all, camera(12, true, 0.5));
    all.push_back(later(kEnhancements, "Engine sound", "Detailed (after a restart)", [] { port::set_choice(port::Choice::EngineSound, 0); }));
    add(all, surroundings(1));
    all.push_back(showroom(1));
    all.push_back(car_details(true));
    all.push_back(quick_restart(1));
    all.push_back(ghost_car(1));
    all.push_back(replay(1));
    all.push_back(race_display(1));
    // Off where the graphics card cannot run them, so no message appears later.
    all.push_back(shadows(ultra && !lambo::rt::shadow_feedback_using_unvalidated_backend() && !lambo::rt::shadow_feedback_capability_missing()));
    return all;
}

// The strongest anti-aliasing that the graphics card has, up to the wanted one.
uint32_t supported_antialiasing(const recomp::config::Config& page, uint32_t wanted) {
    const size_t option = page.get_config_schema().options_by_id.at("msaa_option");
    if (page.is_config_option_disabled(option)) return uint32_t(Antialiasing::None);
    while (wanted > uint32_t(Antialiasing::None) && page.get_enum_option_disabled(option, wanted)) --wanted;
    return wanted;
}

} // namespace

std::vector<GraphicsPreset> graphics_presets() {
    return {
        {4, "Authentic", "Authentic 1997", "Apply the Authentic 1997 preset?", authentic()},
        {1, "LowHardware", "Low hardware", "Apply the Low hardware preset?", low_hardware()},
        {2, "Modern", "Modern 2026 (recommended)", "Apply the Modern 2026 preset?", modern(false)},
        {3, "Ultra", "Ultra", "Apply the Ultra preset?", modern(true)},
    };
}

std::string review_text(const GraphicsPreset& preset) {
    std::string text = "Review what this preset changes:\n";
    std::string tab;
    for (const auto& change : preset.changes) {
        if (change.tab != tab) {
            tab = change.tab;
            text += "\n" + tab + (change.option.empty() ? " when Graphics Apply runs:\n" : ":\n");
        }
        text += "- " + change.label + " = " + change.text + "\n";
    }
    return text + "\nEverything else stays, such as races, driving, controllers, window size and texture packs. "
        "Graphics Apply saves the preset; Discard cancels it. "
        "Launch-time environment overrides still take priority.";
}

void stage_preset(recomp::config::Config& page, const GraphicsPreset& preset) {
    for (const auto& change : preset.changes) {
        if (change.option.empty()) continue;
        page.update_option_value(change.option, change.option == "msaa_option"
            ? recomp::config::ConfigValueVariant(supported_antialiasing(page, std::get<uint32_t>(change.value))) : change.value);
    }
}

void apply_staged_preset(uint32_t value) {
    if (value == kKeepGraphicsChoices) return;
    for (const auto& preset : graphics_presets())
        if (preset.value == value)
            for (const auto& change : preset.changes)
                if (change.apply) change.apply();
}

} // namespace lambo::ui
