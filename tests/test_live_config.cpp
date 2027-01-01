#include <barrier>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>

#include "json/json.hpp"
#include "lambo_config.h"
#include "lambo_handheld.h"
#include "lambo_settings_revision.h"
#include "lambo_player_name.h"
#include "recomp.h"

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

nlohmann::json read_json(const std::filesystem::path& path) {
    std::ifstream in(path);
    nlohmann::json result;
    in >> result;
    return result;
}

void environment(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

} // namespace

// lambo_config.cpp normally calls into the runtime. This focused test only needs
// to verify the port-owned snapshot and persistent representation.
namespace ultramodern::renderer {
int graphics_config_apply_count = 0;
GraphicsConfig last_live_graphics{};
void set_graphics_config(const GraphicsConfig& cfg) {
    ++graphics_config_apply_count;
    last_live_graphics = cfg;
}
}

int main() {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("lambo-config-test-" + std::to_string(unique));
    const auto path = dir / "graphics.json";
    const auto player_path = dir / "player.json";
#if defined(_WIN32)
    _putenv_s("LAMBO_GRAPHICS_CONFIG", path.string().c_str());
    _putenv_s("LAMBO_PLAYER_CONFIG", player_path.string().c_str());
    _putenv_s("LAMBO_MENU_STICK_SENSITIVITY", "");
#else
    setenv("LAMBO_GRAPHICS_CONFIG", path.string().c_str(), 1);
    setenv("LAMBO_PLAYER_CONFIG", player_path.string().c_str(), 1);
    unsetenv("LAMBO_MENU_STICK_SENSITIVITY");
#endif

    using ultramodern::renderer::WindowMode;
    auto cfg = lambo::config::load_and_apply_graphics(WindowMode::Fullscreen);
    expect(cfg.wm_option == WindowMode::Fullscreen &&
           lambo::config::current_graphics().wm_option == WindowMode::Fullscreen &&
           ultramodern::renderer::last_live_graphics.wm_option == WindowMode::Fullscreen,
           "fullscreen launch override reaches the frontend and renderer");
    expect(read_json(path).at("wm_option") == "Windowed", "fullscreen launch keeps the saved default");
    cfg.rr_manual_value = 95;
    lambo::config::apply_graphics(cfg);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("wm_option") == "Windowed", "applying unrelated settings keeps the saved mode");
    lambo::config::update_saved_window_mode(WindowMode::Fullscreen);
    lambo::config::flush_pending_graphics_updates();
    cfg = lambo::config::load_and_apply_graphics(WindowMode::Windowed);
    expect(cfg.wm_option == WindowMode::Windowed && read_json(path).at("wm_option") == "Fullscreen",
           "windowed launch overrides a saved fullscreen mode for one run");
    cfg = lambo::config::default_graphics_config();
    lambo::config::save_graphics(cfg);
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::remove_blue_hud_bar(), "blue HUD bar removal defaults off");
    lambo::config::set_remove_blue_hud_bar(true);
    expect(lambo::config::remove_blue_hud_bar(), "blue HUD bar removal updates live");
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("remove_blue_hud_bar") == true, "blue HUD bar removal persists");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::remove_blue_hud_bar(), "blue HUD bar removal reloads");
    lambo::config::set_remove_blue_hud_bar(false);
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::remove_blue_hud_bar(), "blue HUD bar can be restored persistently");
    expect(lambo::config::race_cars() == 6, "race field defaults to six");
    lambo::config::set_race_cars(16);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("race_cars") == 16, "race field persists");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::race_cars() == 16, "race field reloads");
    lambo::config::set_race_cars(1);
    expect(lambo::config::race_cars() == 2, "race field lower bound");
    lambo::config::set_race_cars(100);
    expect(lambo::config::race_cars() == 16, "race field upper bound");
    lambo::config::set_race_cars(6);
    expect(!lambo::config::car_select_info(), "car select info defaults off");
    lambo::config::set_car_select_info(true);
    expect(lambo::config::car_select_info(), "car select info updates live");
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("car_select_info") == true, "car select info persists");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::car_select_info(), "car select info reloads");
    lambo::config::set_car_select_info(false);
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::car_select_info(), "car select info can be restored persistently");
    expect(!lambo::config::tire_display(), "tire display defaults off");
    lambo::config::set_tire_display(true);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("tire_display") == true, "tire display persists");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::tire_display(), "tire display reloads");
    lambo::config::set_tire_display(false);
    expect(!lambo::config::tire_display(), "tire display turns off live");
    expect(!lambo::config::automatic_pit_stops(), "pit assistance defaults off");
    lambo::config::set_automatic_pit_stops(true);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("automatic_pit_stops") == true, "pit assistance persists");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::automatic_pit_stops(), "pit assistance reloads");
    lambo::config::set_automatic_pit_stops(false);

    using lambo::config::Handling;
    expect(lambo::config::physics_rate() == 30, "physics defaults to the original rate");
    expect(lambo::config::handling() == Handling::Original && !lambo::config::glancing_walls(),
           "handling defaults to the original");
    for (const auto& [asked, kept] : {std::pair{60, 60}, {120, 120}, {0, 30}, {90000, 120}}) {
        lambo::config::set_physics_rate(asked);
        expect(lambo::config::physics_rate() == kept, "physics rate is not 30, 60 or 120");
    }
    expect(lambo::config::native_tick_rate() == 30, "the game rate defaults to the original");
    for (const auto& [asked, kept] : {std::pair{120, 120}, {61, 60}, {-5, 30}, {60, 60}}) {
        lambo::config::set_native_tick_rate(asked);
        expect(lambo::config::native_tick_rate() == kept, "game rate is not 30, 60 or 120");
    }
    lambo::config::set_handling(Handling::Loose);
    lambo::config::set_glancing_walls(true);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("physics_rate") == 120 && read_json(path).at("native_tick_rate") == 60 && read_json(path).at("handling") == "loose" &&
           read_json(path).at("glancing_walls") == true, "physics settings persist");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::physics_rate() == 120 && lambo::config::native_tick_rate() == 60 && lambo::config::handling() == Handling::Loose &&
           lambo::config::glancing_walls(), "physics settings reload");
    lambo::config::set_physics_rate(30);
    lambo::config::set_native_tick_rate(30);
    lambo::config::set_handling(Handling::Original);
    lambo::config::set_glancing_walls(false);

    expect(lambo::config::arcade_time_bonus() == lambo::config::ArcadeTimeBonus::Hard &&
           lambo::config::arcade_checkpoint_bonus() == 0, "Arcade time bonus defaults to Hard");
    lambo::config::set_arcade_time_bonus(lambo::config::ArcadeTimeBonus::Moderate);
    expect(lambo::config::arcade_checkpoint_bonus() == 2, "Moderate adds two seconds");
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("arcade_time_bonus") == "moderate", "Arcade time bonus persists");
    lambo::config::set_arcade_time_bonus(lambo::config::ArcadeTimeBonus::Easy);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("arcade_time_bonus") == "easy" &&
           lambo::config::arcade_checkpoint_bonus() == 4, "Easy adds four seconds and persists");
    {
        auto saved = read_json(path);
        saved["arcade_time_bonus"] = "impossible";
        std::ofstream file(path);
        file << saved;
    }
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::arcade_time_bonus() == lambo::config::ArcadeTimeBonus::Hard,
           "an unknown Arcade time bonus is Hard");
    lambo::config::set_arcade_time_bonus(lambo::config::ArcadeTimeBonus::Hard);
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();

    expect(lambo::config::menu_stick_sensitivity() == 1.0, "menu stick sensitivity defaults to stock");
    lambo::config::set_menu_stick_sensitivity(1.8);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("menu_stick_sensitivity") == 1.8, "menu stick sensitivity persists");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::menu_stick_sensitivity() == 1.8, "menu stick sensitivity reloads");
    lambo::config::set_menu_stick_sensitivity(0.0);
    expect(lambo::config::menu_stick_sensitivity() == 1.0, "menu stick sensitivity clamps up to stock");
    lambo::config::set_menu_stick_sensitivity(9.0);
    expect(lambo::config::menu_stick_sensitivity() == 2.5, "menu stick sensitivity clamps down to max");
#if defined(_WIN32)
    _putenv_s("LAMBO_MENU_STICK_SENSITIVITY", "2.0");
#else
    setenv("LAMBO_MENU_STICK_SENSITIVITY", "2.0", 1);
#endif
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::menu_stick_sensitivity() == 2.0, "menu stick sensitivity env override");
    lambo::config::set_menu_stick_sensitivity(1.0);
    lambo::config::flush_pending_graphics_updates();
#if defined(_WIN32)
    _putenv_s("LAMBO_MENU_STICK_SENSITIVITY", "");
#else
    unsetenv("LAMBO_MENU_STICK_SENSITIVITY");
#endif
    lambo::config::load_and_apply_graphics();

    // Ray-traced shadows are opt-in: Original stays the default.
    expect(!lambo::config::rt_shadows(), "ray-traced shadows default to Original");
    expect(lambo::config::rt_shadow_rays() == 8, "shadow rays default");
    expect(lambo::config::rt_shadow_softness() == 0.5, "authored softness default");
    lambo::config::set_rt_shadows(true);
    lambo::config::set_rt_shadow_rays(16);
    lambo::config::set_rt_shadow_softness(2.0);
    lambo::config::flush_pending_graphics_updates();
    {
        const auto saved = read_json(path);
        expect(saved.at("rt_shadows") == true && saved.at("rt_shadow_rays") == 16 &&
               saved.at("rt_shadow_softness") == 2.0, "ray-traced shadow settings persist");
    }
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::rt_shadows() && lambo::config::rt_shadow_rays() == 16 &&
           lambo::config::rt_shadow_softness() == 2.0, "ray-traced shadow settings reload");
    lambo::config::set_rt_shadow_rays(5);
    expect(lambo::config::rt_shadow_rays() == 4, "unsupported ray count snaps to a quality level");
    lambo::config::set_rt_shadow_rays(1000);
    expect(lambo::config::rt_shadow_rays() == 16, "ray count clamps to the highest quality");
    lambo::config::set_rt_shadow_softness(9.0);
    expect(lambo::config::rt_shadow_softness() == 5.0, "softness clamps to 5 degrees");
    lambo::config::set_rt_shadow_softness(-1.0);
    expect(lambo::config::rt_shadow_softness() == 0.0, "softness clamps to hard shadows");
    environment("LAMBO_RT_SHADOWS", "0");
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::rt_shadows(), "LAMBO_RT_SHADOWS=0 forces Original");
    environment("LAMBO_RT_SHADOWS", nullptr);
    lambo::config::set_rt_shadows(false);
    lambo::config::set_rt_shadow_rays(8);
    lambo::config::set_rt_shadow_softness(0.5);
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::rt_shadows(), "Original restored");

    // HDR output is opt-in and bounded, whatever the file or the caller says.
    expect(!lambo::config::hdr() && lambo::config::hdr_paper_white() == 200 &&
           lambo::config::hdr_peak_brightness() == 0 && lambo::config::hdr_highlights() == 0.5, "HDR defaults");
    lambo::config::set_hdr(true);
    lambo::config::set_hdr_paper_white(5000);
    lambo::config::set_hdr_peak_brightness(1000);
    lambo::config::set_hdr_highlights(-1);
    expect(lambo::config::hdr_paper_white() == 500 && lambo::config::hdr_highlights() == 0, "HDR setters clamp");
    lambo::config::flush_pending_graphics_updates();
    {
        auto saved = read_json(path);
        expect(saved.at("hdr") == true && saved.at("hdr_paper_white") == 500.0 &&
               saved.at("hdr_peak_brightness") == 1000 && saved.at("hdr_highlights") == 0.0, "HDR settings persist");
        saved["hdr_paper_white"] = 1;
        saved["hdr_peak_brightness"] = 90;
        saved["hdr_highlights"] = 7;
        std::ofstream file(path);
        file << saved;
    }
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::hdr() && lambo::config::hdr_paper_white() == 80 &&
           lambo::config::hdr_peak_brightness() == 400 && lambo::config::hdr_highlights() == 1, "HDR file values are bounded");
    lambo::config::set_hdr_peak_brightness(1400);
    expect(lambo::config::hdr_peak_brightness() == 1500, "peak brightness snaps to the nearest choice");
    lambo::config::set_hdr_peak_brightness(2147483647);
    expect(lambo::config::hdr_peak_brightness() == 4000, "peak brightness stops at the last choice");
    lambo::config::set_hdr_peak_brightness(-5);
    expect(lambo::config::hdr_peak_brightness() == 0, "a negative peak brightness means automatic");
    environment("LAMBO_HDR", "0");
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::hdr(), "LAMBO_HDR=0 forces normal output");
    environment("LAMBO_HDR", nullptr);
    lambo::config::set_hdr(false);
    lambo::config::set_hdr_paper_white(200);
    lambo::config::set_hdr_highlights(0.5);
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::hdr() && lambo::config::hdr_paper_white() == 200, "HDR defaults restored");

    // Effects on the race picture are off by default, bounded, and saved by name.
    using lambo::config::Choice;
    expect(lambo::config::choice(Choice::ToneMap) == 0 && lambo::config::choice(Choice::Bloom) == 0 &&
           lambo::config::post_motion_blur() == 0 && !lambo::config::post_vignette(), "effects are off by default");
    lambo::config::set_choice(Choice::ToneMap, 1);
    lambo::config::set_choice(Choice::Bloom, 3);
    lambo::config::set_post_motion_blur(9);
    lambo::config::set_post_vignette(true);
    lambo::config::flush_pending_graphics_updates();
    {
        auto saved = read_json(path);
        expect(saved.at("post_tonemap") == "Filmic" && saved.at("post_bloom") == "High" &&
               saved.at("post_motion_blur") == 1.0 && saved.at("post_vignette") == true, "effects persist");
        saved["post_tonemap"] = "Vibrant";
        saved["post_bloom"] = "Blinding";
        saved["post_motion_blur"] = -1;
        std::ofstream file(path);
        file << saved;
    }
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::choice(Choice::ToneMap) == 2 && lambo::config::choice(Choice::Bloom) == 0 &&
           lambo::config::post_motion_blur() == 0, "unknown effect values are the original game");
    lambo::config::set_choice(Choice::Bloom, 99);
    expect(lambo::config::choice(Choice::Bloom) == 0, "a choice outside the list is the first one");
    expect(lambo::config::choice(Choice::CarReflections) == 0 && lambo::config::choice(Choice::ModernVfx) == 0 &&
           lambo::config::choice(Choice::DynamicResolution) == 0 && lambo::config::choice(Choice::PerformanceOverlay) == 0 &&
           lambo::config::choice(Choice::EngineSound) == 0, "car reflections and new effects are off by default");
    // The contract in lambo_config.h: the first name is the default, and the original game but for the
    // engines and the settings that only shape a chosen weather.
    for (int i = 0; i < int(Choice::Count); ++i) {
        const std::string first = lambo::config::choice_names(Choice(i))[0];
        const char* own = Choice(i) == Choice::EngineSound ? "Detailed" : Choice(i) == Choice::RainStyle ? "Modern"
            : Choice(i) == Choice::CustomMusic ? "On"
            : Choice(i) == Choice::ReverseCircuits ? "Win them"
            : Choice(i) >= Choice::WeatherRound1 && Choice(i) <= Choice::WeatherRound12 ? "Same" : nullptr;
        expect(own ? first == own : first == "Off" || first == "Original", "the default of a choice");
    }
    lambo::config::merge_settings(R"({"post_bloom":"Low"})");
    expect(lambo::config::choice(Choice::Bloom) == 1 && lambo::config::choice(Choice::ToneMap) == 2, "merged settings keep the others");
    lambo::config::set_choice(Choice::ToneMap, 0);
    lambo::config::set_choice(Choice::Bloom, 0);
    lambo::config::set_post_vignette(false);
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();

    // Weather and time of day: off by default, a choice for each championship round.
    for (int round = 0; round < 12; ++round)
        expect(lambo::config::choice(lambo::config::weather_round(round)) == 0, "rounds follow the race setting by default");
    expect(lambo::config::choice(lambo::config::Choice::Weather) == 0 && lambo::config::rain_amount() == 0.7 && lambo::config::rain_droplets(),
           "original weather by default");
    lambo::config::set_choice(lambo::config::weather_round(11), 3);
    lambo::config::set_rain_amount(7);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("weather_round_12") == "Night" && read_json(path).at("rain_amount") == 1.0, "a round and a clamped rain amount persist");
    lambo::config::set_choice(lambo::config::weather_round(11), 0);
    lambo::config::set_rain_amount(0.7);

    // The computer drivers and the grid are the original game's by default.
    using lambo::config::Number;
    expect(lambo::config::choice(Choice::AiPaceMode) == 0 && lambo::config::choice(Choice::Slipstream) == 0 &&
               lambo::config::choice(Choice::GridOrder) == 0 && lambo::config::number(Number::AiSkill) == 100, "original rivals by default");
    lambo::config::set_choice(Choice::AiPaceMode, 2);
    lambo::config::set_choice(Choice::GridOrder, 1);
    lambo::config::set_number(Number::AiSkill, 500);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("ai_pace_mode") == "Rivals" && read_json(path).at("grid_order") == "Random" && read_json(path).at("ai_skill") == 120,
           "rivals persist, with a skill inside its limits");
    lambo::config::merge_settings(R"({"ai_skill":10})");
    expect(lambo::config::number(Number::AiSkill) == 50, "a skill from a file is limited too");
    lambo::config::set_choice(Choice::AiPaceMode, 0);
    lambo::config::set_choice(Choice::GridOrder, 0);
    lambo::config::set_number(Number::AiSkill, 100);

    // Volumes are full by default, bounded and saved by name.
    using lambo::config::Volume;
    for (int i = 0; i < int(Volume::Count); ++i) expect(lambo::config::volume(Volume(i)) == 1.0, "full volume by default");
    lambo::config::set_volume(Volume::Music, 0.35);
    lambo::config::set_volume(Volume::Engine, -4);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("music_volume") == 0.35 && read_json(path).at("engine_volume") == 0.0 && lambo::config::volume(Volume::Environment) == 1.0,
           "volumes persist and are bounded");
    lambo::config::merge_settings(R"({"music_volume":"loud","engine_volume":9})");
    expect(lambo::config::volume(Volume::Engine) == 1.0, "a volume above the range is full");
    lambo::config::set_volume(Volume::Music, 1);

    // Imported scenery brightness is a bounded share.
    expect(lambo::config::wdc_scenery_brightness() == 0.8, "scenery brightness default");
    lambo::config::set_wdc_scenery_brightness(3);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("wdc_scenery_brightness") == 1.0, "scenery brightness clamps and persists");
    {
        auto saved = read_json(path);
        saved["wdc_scenery_brightness"] = -1;
        std::ofstream file(path);
        file << saved;
    }
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::wdc_scenery_brightness() == 0, "a file cannot lower scenery brightness below zero");
    lambo::config::set_wdc_scenery_brightness(std::numeric_limits<double>::quiet_NaN());
    expect(lambo::config::wdc_scenery_brightness() == 0.8, "scenery brightness that is not a number is the default");
    lambo::config::set_wdc_scenery_brightness(0.8);

    lambo::config::flush_pending_graphics_updates();
    expect(std::filesystem::exists(path), "first load creates graphics.json");
    expect(cfg.ar_option == ultramodern::renderer::AspectRatio::Expand,
           "enhancement-oriented aspect default is preserved");

    // Runtime updates must merge over hand edits rather than reconstructing the
    // whole document from the fixed C++ schema.
    auto hand_edited = read_json(path);
    hand_edited["custom_renderer_tweak"] = "keep me";
    hand_edited["texture_pack"] = "manual-texture-pack";
    {
        std::ofstream output(path);
        output << hand_edited.dump(4) << '\n';
    }

    cfg.msaa_option = ultramodern::renderer::Antialiasing::MSAA4X;
    cfg.rr_option = ultramodern::renderer::RefreshRate::Manual;
    cfg.rr_manual_value = 120;
    lambo::config::apply_graphics(cfg);
    lambo::config::flush_pending_graphics_updates();
    expect(lambo::config::current_graphics().msaa_option ==
               ultramodern::renderer::Antialiasing::MSAA4X,
           "graphics menu changes update the live snapshot");
    expect(read_json(path).at("custom_renderer_tweak") == "keep me" &&
               read_json(path).at("texture_pack") == "manual-texture-pack",
           "graphics menu changes preserve unrelated hand edits");

    // The legacy texture pack stays a compatibility override after it lost its
    // Graphics control: LAMBO_TEXTURE_PACK wins over the file for the renderer,
    // is never written back to graphics.json, and stops applying once unset.
    // Drive the file side through the port writer, which is also the documented
    // migration path; a hand edit alone would not refresh the in-memory snapshot.
    lambo::config::set_texture_pack_path("manual-texture-pack");
    lambo::config::flush_pending_graphics_updates();
    expect(lambo::config::texture_pack_path() == "manual-texture-pack",
           "the compatibility texture pack persists to graphics.json");
#if defined(_WIN32)
    _putenv_s("LAMBO_TEXTURE_PACK", "env-texture-pack");
#else
    setenv("LAMBO_TEXTURE_PACK", "env-texture-pack", 1);
#endif
    expect(lambo::config::texture_pack_path() == "env-texture-pack",
           "LAMBO_TEXTURE_PACK overrides the graphics.json texture pack");
    expect(read_json(path).at("texture_pack") == "manual-texture-pack",
           "the environment override is not persisted to graphics.json");
#if defined(_WIN32)
    _putenv_s("LAMBO_TEXTURE_PACK", "");
#else
    unsetenv("LAMBO_TEXTURE_PACK");
#endif
    expect(lambo::config::texture_pack_path() == "manual-texture-pack",
           "unsetting LAMBO_TEXTURE_PACK restores the graphics.json texture pack");

    const int live_apply_count_before_api_change = ultramodern::renderer::graphics_config_apply_count;
    cfg.api_option = ultramodern::renderer::GraphicsApi::Vulkan;
    lambo::config::apply_graphics(cfg, false);
    lambo::config::flush_pending_graphics_updates();
    expect(ultramodern::renderer::graphics_config_apply_count == live_apply_count_before_api_change,
           "restart-only graphics API changes do not reconfigure the live renderer");
    expect(read_json(path).at("api_option") == "Vulkan",
           "restart-only graphics API changes persist");

    cfg.hpfb_option = ultramodern::renderer::HighPrecisionFramebuffer::On;
    lambo::config::apply_graphics(cfg);
    expect(ultramodern::renderer::last_live_graphics.api_option ==
               ultramodern::renderer::GraphicsApi::Auto,
           "later live updates retain the renderer's startup API");

    lambo::config::set_widescreen_fog_match(false);
    lambo::config::set_widescreen_sky_match(false);
    lambo::config::set_no_lod(false);
    lambo::config::set_no_lod_circuit(4, true);
    lambo::config::set_global_fog_scale(1.5);
    lambo::config::set_global_draw_distance(2.0);
    lambo::config::set_camera_distance_scale(0.65);
    lambo::config::set_camera_height_scale(0.5);
    lambo::config::set_camera_fov_add(10.0);
    expect(!lambo::config::widescreen_fog_match(), "fog toggle updates live");
    expect(!lambo::config::widescreen_sky_match(), "sky toggle updates live");
    expect(!lambo::config::no_lod(), "LOD toggle updates live");
    expect(lambo::config::no_lod_circuit(4), "per-circuit visibility updates live");
    expect(lambo::config::global_fog_scale() == 1.5, "fog scale updates live");
    expect(lambo::config::global_draw_distance() == 2.0, "draw distance updates live");
    expect(lambo::config::camera_distance_scale() == 0.65, "camera distance scale updates live");
    expect(lambo::config::camera_height_scale() == 0.5, "camera height scale updates live");
    expect(lambo::config::camera_fov_add() == 10.0, "camera FOV delta updates live");

    lambo::config::update_saved_window_mode(ultramodern::renderer::WindowMode::Fullscreen);
    lambo::config::flush_pending_graphics_updates();
    const auto json = read_json(path);
    expect(json.at("wm_option") == "Fullscreen", "fullscreen selection persists");
    expect(json.at("msaa_option") == "MSAA4X", "graphics selection persists");
    expect(json.at("rr_option") == "Manual" && json.at("rr_manual_value") == 120,
           "manual frame rate persists");
    expect(json.at("widescreen_fog_match") == false, "fog toggle persists");
    expect(json.at("widescreen_sky_match") == false, "sky toggle persists");
    expect(json.at("no_lod") == false, "LOD toggle persists");
    expect(json.at("no_lod_circuit").at(4) == true, "per-circuit visibility persists");
    expect(json.at("fog_scale") == 1.5, "fog scale persists");
    expect(json.at("draw_distance") == 2.0, "draw distance persists");
    expect(json.at("camera_distance_scale") == 0.65, "camera distance scale persists");
    expect(json.at("camera_height_scale") == 0.5, "camera height scale persists");
    expect(json.at("camera_fov_add") == 10.0, "camera FOV delta persists");

    // Camera movement: off by default, live, saved, limited and reloaded.
    expect(json.at("camera_dynamic_fov") == 0.0 && json.at("camera_chase_dynamics") == false &&
           json.at("camera_shake_strength") == 0.0 && json.at("camera_extra_views") == false,
           "the original camera is the default");
    lambo::config::set_camera_dynamic_fov(12.0);
    lambo::config::set_camera_chase_dynamics(true);
    lambo::config::set_camera_shake_strength(0.6);
    lambo::config::set_camera_extra_views(true);
    lambo::config::flush_pending_graphics_updates();
    const auto moving = read_json(path);
    expect(moving.at("camera_dynamic_fov") == 12.0 && moving.at("camera_chase_dynamics") == true &&
           moving.at("camera_shake_strength") == 0.6 && moving.at("camera_extra_views") == true,
           "camera movement persists");
    lambo::config::set_camera_dynamic_fov(500.0);
    lambo::config::set_camera_shake_strength(-3.0);
    expect(json.at("rear_view_mirror") == "Off", "the rear-view mirror is off by default");
    lambo::config::set_choice(lambo::config::Choice::RearViewMirror, 1);
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("rear_view_mirror") == "On", "the rear-view mirror persists");
    lambo::config::set_choice(lambo::config::Choice::RearViewMirror, 0);
    expect(lambo::config::camera_dynamic_fov() == 20.0 && lambo::config::camera_shake_strength() == 0.0,
           "camera movement clamps");
    lambo::config::set_camera_dynamic_fov(std::numeric_limits<double>::quiet_NaN());
    expect(lambo::config::camera_dynamic_fov() == 0.0, "a broken speed view is off");

    // Out-of-range values are clamped, not rejected: the ROM-authored defaults
    // (900 / 200 / +0) must round-trip exactly so stock presentation is stable.
    lambo::config::set_camera_distance_scale(99.0);
    lambo::config::set_camera_height_scale(-5.0);
    lambo::config::set_camera_fov_add(500.0);
    expect(lambo::config::camera_distance_scale() == 3.0, "camera distance scale clamps high");
    expect(lambo::config::camera_height_scale() == 0.2, "camera height scale clamps low");
    expect(lambo::config::camera_fov_add() == 60.0, "camera FOV delta clamps high");

    lambo::config::set_show_launcher(true);
    lambo::config::flush_pending_graphics_updates();
    expect(lambo::config::show_launcher() == true, "show_launcher toggle updates snapshot");
    expect(read_json(path).at("show_launcher") == true, "show_launcher persists to json");

    expect(!lambo::config::skip_copyright_screen(), "skip copyright screen defaults off");
    lambo::config::set_skip_copyright_screen(true);
    expect(lambo::config::skip_copyright_screen(), "skip copyright screen updates live");
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("skip_copyright_screen") == true, "skip copyright screen persists");
    lambo::config::load_and_apply_graphics();
    expect(lambo::config::skip_copyright_screen(), "skip copyright screen reloads");
    lambo::config::set_skip_copyright_screen(false);
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::skip_copyright_screen(), "skip copyright screen can be restored persistently");

    std::vector<uint8_t> memory(0x800000);
    uint8_t* rdram = memory.data();
    const gpr driver_index = (gpr)(int32_t)0x800CE6A6u;
    const gpr player_one_name = (gpr)(int32_t)0x800A4826u;
    MEM_H(0, driver_index) = 1;
    const std::string edited = "CHAMP";
    for (int i = 0; i < 13; ++i) {
        MEM_B(i, player_one_name) = i < (int)edited.size() ? edited[(size_t)i] : 0;
    }
    lambo_player_name_save(rdram);
    expect(read_json(player_path).at("name") == edited, "confirmed ROM name persists");

    for (int i = 0; i < 13; ++i) MEM_B(i, player_one_name) = 0;
    lambo_player_name_seed(rdram);
    std::string seeded;
    for (int i = 0; i < 13 && MEM_BU(i, player_one_name) != 0; ++i) {
        seeded.push_back((char)MEM_BU(i, player_one_name));
    }
    expect(seeded == edited, "next run seeds the persisted name into the ROM buffer");

    // The General options page shares the same player.json vocabulary as
    // the ROM hooks: lowercase is uppercased, surrounding whitespace trimmed.
    expect(lambo::player::set_saved_name("  speed  Racer  ") == true,
           "options-page name normalises whitespace and case");
    expect(lambo::player::saved_name() == "SPEED RACER",
           "normalised options-page name round-trips");
    expect(read_json(player_path).at("name") == "SPEED RACER",
           "options-page name persists to player.json");
    expect(lambo::player::set_saved_name("has-digits-1") == false,
           "options-page name rejects ROM-unsupported characters");
    expect(lambo::player::set_saved_name("WAY TOO LONG A NAME") == false,
           "options-page name rejects overlong input");
    expect(lambo::player::saved_name() == "SPEED RACER",
           "rejected options-page input keeps the previous name");
    lambo::player::clear_saved_name();
    expect(lambo::player::saved_name().empty(), "cleared name falls back to ROM default");
    expect(!std::filesystem::exists(player_path), "cleared name removes player.json");

    // Hand-edited player.json goes through the same normalisation as typed
    // input instead of injecting raw padding into RDRAM.
    {
        std::ofstream output(player_path);
        output << nlohmann::json{{"name", "  FAST  "}};
    }
    lambo::player::reload_saved_name();
    expect(lambo::player::saved_name() == "FAST",
           "hand-edited padded name normalises on load");

    // Launch overrides beat live edits without consulting the environment on
    // each read. Clearing them takes effect at the next startup/config load.
    for (const char* name : {"LAMBO_FOG_MATCH_1P", "LAMBO_SKY_MATCH_1P", "LAMBO_NO_LOD"})
        environment(name, "1");
    environment("LAMBO_FOG_SCALE", "0.25");
    environment("LAMBO_DRAW_DISTANCE", "0");
    environment("LAMBO_CAMERA_DISTANCE_SCALE", "9");
    environment("LAMBO_CAMERA_HEIGHT_SCALE", "0");
    environment("LAMBO_CAMERA_FOV_ADD", "100");
    environment("LAMBO_MENU_STICK_SENSITIVITY", "0");
    lambo::config::flush_pending_graphics_updates();
    lambo::config::load_and_apply_graphics();
    lambo::config::set_no_lod(false);
    expect(lambo::config::widescreen_fog_match() && lambo::config::widescreen_sky_match() &&
           lambo::config::no_lod(), "boolean launch overrides beat stored/live settings");
    expect(lambo::config::fog_scale(4) == 0.25 && lambo::config::draw_distance(4) == 0.0,
           "numeric overrides bypass circuit factors and retain unlimited distance");
    expect(lambo::config::camera_distance_scale() == 3.0 &&
           lambo::config::camera_height_scale() == 0.2 &&
           lambo::config::camera_fov_add() == 60.0 &&
           lambo::config::menu_stick_sensitivity() == 1.0,
           "captured camera/menu overrides retain their bounds");
    for (const char* name : {"LAMBO_FOG_MATCH_1P", "LAMBO_SKY_MATCH_1P", "LAMBO_NO_LOD",
                            "LAMBO_FOG_SCALE", "LAMBO_DRAW_DISTANCE",
                            "LAMBO_CAMERA_DISTANCE_SCALE", "LAMBO_CAMERA_HEIGHT_SCALE",
                            "LAMBO_CAMERA_FOV_ADD", "LAMBO_MENU_STICK_SENSITIVITY"})
        environment(name, nullptr);
    expect(lambo::config::no_lod() && lambo::config::fog_scale(4) == 0.25,
           "environment mutations do not change a running configuration");
    lambo::config::flush_pending_graphics_updates();
    expect(read_json(path).at("no_lod") == false && read_json(path).at("fog_scale") == 1.5,
           "launch overrides are not written to the saved settings");
    lambo::config::load_and_apply_graphics();
    expect(!lambo::config::no_lod() && lambo::config::fog_scale(4) == 1.5 &&
           lambo::config::draw_distance(4) == 2.0 &&
           lambo::config::camera_distance_scale() == 3.0,
           "config reload recaptures cleared overrides and restores stored settings");

    // Thread contract of the GraphicsConfig snapshot (issue #265): the settings
    // Apply writes it on the render thread while the main-thread pump reads it.
    // A reader must always get one whole applied config, never fields from two.
    // The two configs differ in every field so any mix is detectable. A torn
    // read is timing-dependent. The source check verifies the guard placement
    // regardless of how these threads are scheduled.
    {
        using namespace ultramodern::renderer;
        GraphicsConfig first = lambo::config::default_graphics_config();
        first.res_option = Resolution::Original;
        first.wm_option = WindowMode::Windowed;
        first.hr_option = HUDRatioMode::Original;
        first.api_option = GraphicsApi::D3D12;
        first.ar_option = AspectRatio::Original;
        first.msaa_option = Antialiasing::None;
        first.rr_option = RefreshRate::Original;
        first.hpfb_option = HighPrecisionFramebuffer::Off;
        first.rr_manual_value = 30;
        first.ds_option = 1;
        first.developer_mode = false;
        GraphicsConfig second = first;
        second.res_option = Resolution::Auto;
        second.wm_option = WindowMode::Fullscreen;
        second.hr_option = HUDRatioMode::Clamp16x9;
        second.api_option = GraphicsApi::Vulkan;
        second.ar_option = AspectRatio::Expand;
        second.msaa_option = Antialiasing::MSAA4X;
        second.rr_option = RefreshRate::Manual;
        second.hpfb_option = HighPrecisionFramebuffer::On;
        second.rr_manual_value = 240;
        second.ds_option = 4;
        second.developer_mode = true;

        // apply_live=false: this exercises the port snapshot, not the renderer queue.
        lambo::config::apply_graphics(first, false);
        constexpr int rounds = 256;
        std::barrier phase{2};
        std::thread writer([&] {
            for (int round = 0; round < rounds; ++round) {
                phase.arrive_and_wait();
                lambo::config::apply_graphics(round % 2 == 0 ? second : first, false);
                phase.arrive_and_wait();
            }
        });
        bool whole = true;
        bool published = true;
        bool developer_mode_matches = true;
        for (int round = 0; round < rounds; ++round) {
            // Both operations start in the same phase. The next write waits
            // for the reader to check this round's published values.
            phase.arrive_and_wait();
            const GraphicsConfig seen = lambo::config::current_graphics();
            whole &= seen == first || seen == second;
            phase.arrive_and_wait();
            const auto& expected = round % 2 == 0 ? second : first;
            published &= lambo::config::current_graphics() == expected;
            developer_mode_matches &= lambo::config::developer_mode() == expected.developer_mode;
        }
        writer.join();
        lambo::config::flush_pending_graphics_updates();
        expect(whole, "a concurrent reader sees one whole graphics snapshot");
        expect(published, "each writer round publishes the expected graphics snapshot");
        expect(developer_mode_matches, "developer mode follows each published snapshot");

        // Single-field writers go through the same snapshot and keep the rest intact.
        lambo::config::apply_graphics(first, false);
        lambo::config::update_saved_window_mode(WindowMode::Fullscreen);
        lambo::config::set_developer_mode(true);
        GraphicsConfig expected = first;
        expected.wm_option = WindowMode::Fullscreen;
        expected.developer_mode = true;
        expect(lambo::config::current_graphics() == expected && lambo::config::developer_mode(),
               "window-mode and developer-mode writers change only their own field");
        lambo::config::flush_pending_graphics_updates();
    }
    // Every public mutation path must invalidate the frontend when it changes
    // a value. Run at the end so these writes cannot affect the checks above.
    const auto check_revision = [](auto write) {
        const auto before = lambo::settings::revision();
        write();
        expect(lambo::settings::revision() != before, "settings writer did not invalidate frontend");
    };
    namespace port = lambo::config;
#define CHECK_SET(name, value) check_revision([] { port::set_##name(value); })
#define CHECK_BOOL(name) CHECK_SET(name, !port::name())
    CHECK_BOOL(developer_mode); CHECK_BOOL(show_launcher); CHECK_BOOL(skip_copyright_screen);
    CHECK_BOOL(widescreen_fog_match); CHECK_BOOL(widescreen_sky_match);
    CHECK_BOOL(automatic_pit_stops); CHECK_BOOL(remove_blue_hud_bar);
    CHECK_BOOL(tire_display); CHECK_BOOL(car_select_info); CHECK_BOOL(no_lod); CHECK_BOOL(rt_shadows);
    CHECK_BOOL(hdr);
    CHECK_BOOL(glancing_walls);
    CHECK_SET(arcade_time_bonus, port::arcade_time_bonus() == port::ArcadeTimeBonus::Hard ?
        port::ArcadeTimeBonus::Moderate : port::ArcadeTimeBonus::Hard);
    CHECK_SET(native_tick_rate, port::native_tick_rate() == 30 ? 60 : 30);
    CHECK_SET(physics_rate, port::physics_rate() == 30 ? 60 : 30);
    CHECK_SET(handling, port::handling() == port::Handling::Grip ? port::Handling::Loose : port::Handling::Grip);
    CHECK_SET(race_cars, port::race_cars() == 6 ? 8 : 6);
    CHECK_SET(global_fog_scale, port::global_fog_scale() == 1 ? 2 : 1);
    CHECK_SET(global_draw_distance, port::global_draw_distance() == 1 ? 2 : 1);
    CHECK_SET(rt_shadow_rays, port::rt_shadow_rays() == 4 ? 8 : 4);
    CHECK_SET(rt_shadow_softness, port::rt_shadow_softness() == 0 ? 1 : 0);
    CHECK_SET(hdr_paper_white, port::hdr_paper_white() == 200 ? 300 : 200);
    CHECK_SET(hdr_peak_brightness, port::hdr_peak_brightness() == 0 ? 600 : 0);
    CHECK_SET(hdr_highlights, port::hdr_highlights() == 0 ? 1 : 0);
    CHECK_SET(post_motion_blur, port::post_motion_blur() == 0 ? 1 : 0);
    CHECK_BOOL(post_vignette); CHECK_BOOL(rain_droplets);
    CHECK_SET(rain_amount, port::rain_amount() == 1 ? 0.5 : 1);
    check_revision([] { port::set_choice(port::Choice::Bloom, port::choice(port::Choice::Bloom) ? 0 : 1); });
    check_revision([] { port::set_volume(port::Volume::Main, port::volume(port::Volume::Main) == 1 ? 0.5 : 1); });
    check_revision([] { port::set_number(port::Number::AiSkill, port::number(port::Number::AiSkill) == 100 ? 60 : 100); });
    CHECK_SET(wdc_scenery_brightness, port::wdc_scenery_brightness() == 0 ? 1 : 0);
    CHECK_SET(camera_distance_scale, port::camera_distance_scale() == 1 ? 2 : 1);
    CHECK_SET(camera_height_scale, port::camera_height_scale() == 1 ? 2 : 1);
    CHECK_SET(camera_fov_add, port::camera_fov_add() == 0 ? 10 : 0);
    CHECK_SET(camera_dynamic_fov, port::camera_dynamic_fov() == 0 ? 10 : 0);
    CHECK_BOOL(camera_chase_dynamics); CHECK_BOOL(camera_extra_views);
    CHECK_SET(camera_shake_strength, port::camera_shake_strength() == 0 ? 1 : 0);
    CHECK_SET(menu_stick_sensitivity, port::menu_stick_sensitivity() == 1 ? 2 : 1);
    CHECK_SET(texture_pack_path, port::texture_pack_path() + "-changed");
    CHECK_SET(texture_dump_dir, port::texture_dump_dir() + "-changed");
#undef CHECK_BOOL
#undef CHECK_SET
    check_revision([] { port::set_window_size({port::window_size().width == 1920 ? 1280 : 1920, 1080}); });
    for (int circuit = 0; circuit < 6; ++circuit)
        check_revision([circuit] { port::set_no_lod_circuit(circuit, !port::no_lod_circuit(circuit)); });
    const auto other_mode = [] {
        return port::current_graphics().wm_option == ultramodern::renderer::WindowMode::Windowed ?
            ultramodern::renderer::WindowMode::Fullscreen : ultramodern::renderer::WindowMode::Windowed;
    };
    check_revision([&] { auto cfg = port::current_graphics(); cfg.wm_option = other_mode(); port::apply_graphics(cfg); });
    check_revision([&] { port::update_saved_window_mode(other_mode()); });
    port::flush_pending_graphics_updates();
    { auto edited = read_json(path); edited["show_launcher"] = !port::show_launcher();
      std::ofstream file(path); file << edited; }
    check_revision([] { port::load_and_apply_graphics(); });
    check_revision([] { lambo::player::set_saved_name("RACER"); });
    { std::ofstream file(player_path); file << R"({"name":"RELOADED"})"; }
    check_revision([] { lambo::player::reload_saved_name(); });
    check_revision([] { lambo::player::clear_saved_name(); });
    port::flush_pending_graphics_updates();

    // A handheld gets its own first settings, and only its first.
    using lambo::handheld::detect;
    expect(detect(nullptr, "1", "", "") && detect(nullptr, nullptr, "Valve", "Jupiter") &&
           detect("", "0", "Valve", "Galileo") && detect("1", nullptr, "", ""), "a Steam Deck is recognized");
    expect(!detect(nullptr, nullptr, "", "") && !detect(nullptr, "0", "Valve", "Index") &&
           !detect("0", "1", "Valve", "Jupiter"), "other computers are not");
    {
        const auto handheld_path = dir / "handheld.json";
        environment("LAMBO_GRAPHICS_CONFIG", handheld_path.string().c_str());
        environment("LAMBO_HANDHELD", nullptr);
        environment("SteamDeck", "1");
        const auto cfg = port::load_and_apply_graphics();
        expect(cfg.wm_option == WindowMode::Fullscreen && cfg.rr_option == ultramodern::renderer::RefreshRate::Display &&
               port::window_size().width == 1280 && port::window_size().height == 800 &&
               port::choice(port::Choice::DynamicResolution) == 1, "handheld first start");
        const auto saved = read_json(handheld_path);
        expect(saved.at("wm_option") == "Fullscreen" && saved.at("window_height") == 800 &&
               saved.at("dynamic_resolution") == "On", "the first settings are saved, so the player sees them");
        port::update_saved_window_mode(WindowMode::Windowed);
        port::set_choice(port::Choice::DynamicResolution, 0);
        port::flush_pending_graphics_updates();
        expect(port::load_and_apply_graphics().wm_option == WindowMode::Windowed &&
               port::choice(port::Choice::DynamicResolution) == 0, "later starts keep the player's settings");
        std::filesystem::remove(handheld_path);
        environment("LAMBO_HANDHELD", "0");
        expect(port::load_and_apply_graphics().wm_option == WindowMode::Windowed, "LAMBO_HANDHELD=0 turns it off");
        environment("LAMBO_HANDHELD", nullptr);
        environment("SteamDeck", nullptr);
        port::flush_pending_graphics_updates();
    }

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return failures == 0 ? 0 : 1;
}


