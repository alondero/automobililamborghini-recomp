// Persistent graphics configuration (see lambo_config.h).
//
// The schema follows the shared runtime GraphicsConfig vocabulary. The port
// owns persistence, per-key fallback, and the portable-directory escape hatch.
// The in-game settings overlay is the only player-facing settings surface.
#include "lambo_config.h"
#include "lambo_handheld.h"
#include "lambo_settings_revision.h"

#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <optional>
#include <span>
#include <thread>

#include "lambo_log.h"
#include "lambo_paths.h"

#include "json/json.hpp"

namespace {

constexpr const char* kGraphicsFile = "graphics.json";

// Window-size keys live in the same graphics.json (extra keys alongside the
// GraphicsConfig fields); 16:9 default so AspectRatio::Expand widens on first run.
constexpr int kDefaultWindowWidth = 1600;
constexpr int kDefaultWindowHeight = 900;

// The windowed size is read cross-thread: the settings Apply publishes it from the
// render thread (the frontend drains its input queue there) while the window
// owner in main.cpp reads it on the main-thread pump. One lock around the pair
// rather than two atomics, which a reader could catch half-updated.
std::mutex g_window_size_mutex;
lambo::config::WindowSize g_window_size{kDefaultWindowWidth, kDefaultWindowHeight};

// Below the N64 framebuffer is useless, above 8K is a typo -- either way the
// window could not be created, so such a size is refused rather than obeyed.
bool window_size_in_bounds(const lambo::config::WindowSize& size) {
    return size.width >= 320 && size.width <= 7680 && size.height >= 240 && size.height <= 4320;
}

// RT64 texture-replacement paths, persisted as extra graphics.json string
// keys alongside the GraphicsConfig fields (like the window size). Empty = feature off.
std::string g_texture_pack;
std::string g_texture_dump;
std::mutex g_texture_mutex;
std::mutex g_graphics_file_mutex;

// Widen the dense 3P/4P split-screen fog to the open 1P window/colour.
// Enhancement default-on, consistent with the widescreen wave; 1P/2P are unaffected
// regardless (the rewrite self-gates on player count).
std::atomic_bool g_widescreen_fog_match{true};

// Draw the sky panorama in 3P/4P split screen like 1P/2P. Same
// enhancement family as the fog match; 1P/2P take the sky path natively anyway.
std::atomic_bool g_widescreen_sky_match{true};

// Remove the ROM's per-mode LOD reductions: the scene builder
// func_8000A6C0 emits each track segment's scenery layer (record+0xC sub-DL: the
// distant canyon walls / roadside relief) only when players < 2, so 2P-4P races
// lose the far scenery entirely. Default-on; the emit still self-gates on the
// record pointer being non-null, so segments without a scenery DL are unaffected.
std::atomic_bool g_no_lod{true};
std::atomic_bool g_show_launcher{false};
std::atomic_bool g_skip_copyright_screen{false};
std::atomic_int g_race_cars{6};
std::atomic_int g_physics_rate{30};
std::atomic_int g_native_tick_rate{30};
std::atomic<lambo::config::Handling> g_handling{lambo::config::Handling::Original};
std::atomic_bool g_glancing_walls{false};
std::atomic<lambo::config::ArcadeTimeBonus> g_arcade_time_bonus{lambo::config::ArcadeTimeBonus::Hard};
std::atomic_bool g_automatic_pit_stops{false};
std::atomic_bool g_remove_blue_hud_bar{false};
std::atomic_bool g_car_select_info{false};
std::atomic_bool g_tire_display{false};
std::atomic_bool g_slip_rumble{false};

// Per-circuit refinement of the global no_lod. Rationale + JSON key in
// lambo_config.h; see that header for the ship-safe default and the
// basic/pro split.
std::array<std::atomic_bool, 6> g_no_lod_circuit{{true, true, true, false, false, false}};

// Fog density multipliers (see lambo_config.h). Stored as double: the round-trip
// validity check in from_or_default would reject float (0.3 -> 0.3f -> 0.30000001...).
std::atomic<double> g_fog_scale{1.0};
std::array<double, 6> g_fog_scale_circuit{1.0, 1.0, 1.0, 1.0, 1.0, 1.0};

// Draw-distance multipliers (see lambo_config.h). 1.5 covers the worst measured
// authored-radius pop (circuit 5 segment 31 at ~51k units vs its 35000 radius)
// without reaching the cross-track geometry an unlimited radius exposes.
std::atomic<double> g_draw_distance{1.5};
std::array<double, 6> g_draw_distance_circuit{1.0, 1.0, 1.0, 1.0, 1.0, 1.0};

// Chase-camera + FOV sense-of-speed knobs (see lambo_config.h). Defaults are the
// ROM's authored constants: camera at its authored distance, 300 above the track
// anchor, no FOV delta.
std::atomic<double> g_camera_distance_scale{1.0};
std::atomic<double> g_camera_height_scale{1.0};
std::atomic<double> g_camera_fov_add{0.0};
std::atomic<double> g_camera_dynamic_fov{0.0};
std::atomic_bool g_camera_chase_dynamics{false};
std::atomic<double> g_camera_shake_strength{0.0};
std::atomic_bool g_camera_extra_views{false};

// Opt-in menu-navigation stick sensitivity (see lambo_config.h). 1.0 = the ROM's
// authored behaviour (byte-for-byte no-op); only func_800427D4 consults it.
std::atomic<double> g_menu_stick_sensitivity{1.0};

// Ray-traced sun shadows (see lambo_config.h). Original is the default.
std::atomic_bool g_rt_shadows{false};
std::atomic<int> g_rt_shadow_rays{8};
std::atomic<double> g_rt_shadow_softness{0.5};

// HDR display output (see lambo_config.h). Off is the default.
std::atomic_bool g_hdr{false};
std::atomic<double> g_hdr_paper_white{200.0};
std::atomic<int> g_hdr_peak_brightness{0};
std::atomic<double> g_hdr_highlights{0.5};

// Named choices (see lambo_config.h), in the order of enum Choice.
constexpr const char* kToneMapNames[] = {"Original", "Filmic", "Vibrant"};
constexpr const char* kCarReflectionNames[] = {"Off", "Subtle", "Modern"};
constexpr const char* kVfxNames[] = {"Original", "Modern"};
constexpr const char* kSwitchNames[] = {"Off", "On"};
constexpr const char* kOverlayNames[] = {"Off", "FPS only", "Detailed"};
// The only choice whose default is not the original game, so that no player loses the sound they had.
constexpr const char* kEngineSoundNames[] = {"Detailed", "Original"};
constexpr const char* kShowroomNames[] = {"Original", "Modern"};
constexpr const char* kHudStyleNames[] = {"Original", "Modern", "Minimal", "Hidden"};
constexpr const char* kWeatherNames[] = {"Original", "Sunset", "Night", "Wet", "Wet night", "Changing"};
constexpr const char* kWeatherRoundNames[] = {"Same", "Original", "Sunset", "Night", "Wet", "Wet night", "Changing"};
constexpr const char* kRainStyleNames[] = {"Modern", "Retro", "Off"};
constexpr const char* kPaceModeNames[] = {"Original", "Fair", "Rivals"};
constexpr const char* kGridOrderNames[] = {"Original", "Random", "Reverse"};
constexpr const char* kReverseNames[] = {"Win them", "Always open"};
constexpr const char* kGhostNames[] = {"Off", "Best lap", "Chosen"};
constexpr const char* kOwnMusicNames[] = {"On", "Off"};
constexpr const char* kBloomNames[] = {"Off", "Low", "Medium", "High"};
struct NamedChoice {
    const char* key;
    std::span<const char* const> names;
};
constexpr NamedChoice kChoices[] = {
    {"post_tonemap", kToneMapNames},
    {"post_bloom", kBloomNames},
    {"car_reflections", kCarReflectionNames},
    {"modern_vfx", kVfxNames},
    {"dynamic_resolution", kSwitchNames},
    {"performance_overlay", kOverlayNames},
    {"engine_sound", kEngineSoundNames},
    {"hud_style", kHudStyleNames},
    {"custom_music", kOwnMusicNames},
    {"environment_sounds", kSwitchNames},
    {"tunnel_echo", kSwitchNames},
    {"exhaust_pops", kSwitchNames},
    {"quick_restart", kSwitchNames},
    {"showroom", kShowroomNames},
    {"rear_view_mirror", kSwitchNames},
    {"ai_pace_mode", kPaceModeNames},
    {"slipstream", kSwitchNames},
    {"grid_order", kGridOrderNames},
    {"reverse_circuits", kReverseNames},
    {"mirrored", kSwitchNames},
    {"time_trial_ghost", kGhostNames},
    {"race_replay", kSwitchNames},
    {"weather", kWeatherNames},
    {"rain_style", kRainStyleNames},
    {"weather_round_1", kWeatherRoundNames},
    {"weather_round_2", kWeatherRoundNames},
    {"weather_round_3", kWeatherRoundNames},
    {"weather_round_4", kWeatherRoundNames},
    {"weather_round_5", kWeatherRoundNames},
    {"weather_round_6", kWeatherRoundNames},
    {"weather_round_7", kWeatherRoundNames},
    {"weather_round_8", kWeatherRoundNames},
    {"weather_round_9", kWeatherRoundNames},
    {"weather_round_10", kWeatherRoundNames},
    {"weather_round_11", kWeatherRoundNames},
    {"weather_round_12", kWeatherRoundNames},
};
static_assert(std::size(kChoices) == std::size_t(lambo::config::Choice::Count));
std::array<std::atomic<int>, std::size(kChoices)> g_choices{};

int parse_choice(const NamedChoice& choice, const std::string& name) {
    for (std::size_t i = 0; i < choice.names.size(); ++i)
        if (name == choice.names[i]) return int(i);
    LAMBO_LOG_WARN("config", "%s: invalid value \"%s\" -- keeping default\n", choice.key, name.c_str());
    return 0;
}

std::atomic<double> g_post_motion_blur{0.0};
std::atomic_bool g_post_vignette{false};

// In the order of enum Number.
constexpr lambo::config::NumberRange kNumbers[] = {
    {"ai_skill", 100, 50, 120},
};
static_assert(std::size(kNumbers) == std::size_t(lambo::config::Number::Count));
// Each holds the distance from its normal value, so that zero is the default.
std::array<std::atomic<int>, std::size(kNumbers)> g_numbers{};
void store_number(std::size_t i, int value) {
    g_numbers[i].store(std::clamp(value, kNumbers[i].least, kNumbers[i].most) - kNumbers[i].normal);
}

// Volumes, in the order of enum Volume.
constexpr const char* kVolumes[] = {"main_volume", "music_volume", "engine_volume", "environment_volume"};
static_assert(std::size(kVolumes) == std::size_t(lambo::config::Volume::Count));
std::array<std::atomic<double>, std::size(kVolumes)> g_volumes{1.0, 1.0, 1.0, 1.0};
double clamp_volume(double share) { return std::isfinite(share) ? std::clamp(share, 0.0, 1.0) : 1.0; }

constexpr double kDefaultRainAmount = 0.7;
std::atomic<double> g_rain_amount{kDefaultRainAmount};
std::atomic_bool g_rain_droplets{true};

double clamp_rain_amount(double share) {
    return std::isfinite(share) ? std::clamp(share, 0.1, 1.0) : kDefaultRainAmount;
}

constexpr double kDefaultSceneryBrightness = 0.8;
std::atomic<double> g_wdc_scenery_brightness{kDefaultSceneryBrightness};

double clamp_scenery_brightness(double share) {
    return std::isfinite(share) ? std::clamp(share, 0.0, 1.0) : kDefaultSceneryBrightness;
}

// 0 is off for every setting that uses this.
double clamp_or_zero(double value, double most) {
    return std::isfinite(value) ? std::clamp(value, 0.0, most) : 0.0;
}

int snap_shadow_rays(int rays) {
    if (rays <= 6) return 4;
    if (rays <= 12) return 8;
    return 16;
}

double clamp_shadow_softness(double degrees) {
    if (!(degrees > 0.0)) return 0.0;
    return degrees > 5.0 ? 5.0 : degrees;
}

int snap_physics_rate(int hertz) {
    return lambo::config::kPhysicsRates[lambo::config::physics_rate_index(hertz)];
}

// In the order of enum Handling; the words saved in graphics.json.
constexpr const char* kHandlingNames[] = {"original", "grip", "loose"};

const char* handling_name(lambo::config::Handling value) {
    const auto index = static_cast<std::size_t>(value);
    return kHandlingNames[index < std::size(kHandlingNames) ? index : 0];
}

lambo::config::Handling parse_handling(const std::string& name) {
    for (int i = 0; i < int(std::size(kHandlingNames)); ++i)
        if (name == kHandlingNames[i]) return static_cast<lambo::config::Handling>(i);
    LAMBO_LOG_WARN("config", "handling: invalid value \"%s\" -- keeping default\n", name.c_str());
    return lambo::config::Handling::Original;
}

// In the order of enum ArcadeTimeBonus; the words saved in graphics.json.
constexpr const char* kArcadeTimeBonusNames[] = {"hard", "moderate", "easy"};

const char* arcade_time_bonus_name(lambo::config::ArcadeTimeBonus value) {
    const auto index = static_cast<std::size_t>(value);
    return kArcadeTimeBonusNames[index < std::size(kArcadeTimeBonusNames) ? index : 0];
}

lambo::config::ArcadeTimeBonus parse_arcade_time_bonus(const std::string& name) {
    for (int i = 0; i < int(std::size(kArcadeTimeBonusNames)); ++i)
        if (name == kArcadeTimeBonusNames[i]) return static_cast<lambo::config::ArcadeTimeBonus>(i);
    LAMBO_LOG_WARN("config", "arcade_time_bonus: invalid value \"%s\" -- keeping default\n", name.c_str());
    return lambo::config::ArcadeTimeBonus::Hard;
}

// Any positive peak keeps a real limit; only zero or less means automatic.
int snap_hdr_peak(int nits) {
    if (nits <= 0) return 0;
    int nearest = 0;
    for (const int choice : lambo::config::kHdrPeakChoices) {
        if (choice != 0 && (nearest == 0 || std::llabs((long long)choice - nits) < std::llabs((long long)nearest - nits))) nearest = choice;
    }
    return nearest;
}

// This plain snapshot is written before game/render threads start and read by
// hot hooks; any later write would race those readers. Environment overrides are
// launch options while the JSON-backed atomics below them remain live.
struct EnvironmentOverrides {
    std::optional<bool> fog_match, sky_match, no_lod, rt_shadows, hdr, camera_chase_dynamics, camera_extra_views;
    std::optional<double> fog_scale, draw_distance, camera_distance,
                          camera_height, camera_fov, menu_stick, physics_rate, native_tick_rate, camera_dynamic_fov, camera_shake_strength;
} g_environment;

std::optional<bool> environment_bool(const char* name) {
    if (const char* value = std::getenv(name)) return value[0] == '1';
    return std::nullopt;
}

std::optional<double> environment_number(const char* name) {
    if (const char* value = std::getenv(name)) return std::atof(value);
    return std::nullopt;
}

void capture_environment_overrides() {
    g_environment = EnvironmentOverrides{
        .fog_match = environment_bool("LAMBO_FOG_MATCH_1P"),
        .sky_match = environment_bool("LAMBO_SKY_MATCH_1P"),
        .no_lod = environment_bool("LAMBO_NO_LOD"),
        .rt_shadows = environment_bool("LAMBO_RT_SHADOWS"),
        .hdr = environment_bool("LAMBO_HDR"),
        .camera_chase_dynamics = environment_bool("LAMBO_CAMERA_CHASE_DYNAMICS"),
        .camera_extra_views = environment_bool("LAMBO_CAMERA_EXTRA_VIEWS"),
        .fog_scale = environment_number("LAMBO_FOG_SCALE"),
        .draw_distance = environment_number("LAMBO_DRAW_DISTANCE"),
        .camera_distance = environment_number("LAMBO_CAMERA_DISTANCE_SCALE"),
        .camera_height = environment_number("LAMBO_CAMERA_HEIGHT_SCALE"),
        .camera_fov = environment_number("LAMBO_CAMERA_FOV_ADD"),
        .menu_stick = environment_number("LAMBO_MENU_STICK_SENSITIVITY"),
        .physics_rate = environment_number("LAMBO_PHYSICS_RATE"),
        .native_tick_rate = environment_number("LAMBO_NATIVE_TICK_RATE"),
        .camera_dynamic_fov = environment_number("LAMBO_CAMERA_DYNAMIC_FOV"),
        .camera_shake_strength = environment_number("LAMBO_CAMERA_SHAKE_STRENGTH")
    };
}

// Port-owned snapshot read by the settings overlay and the window-mode
// reconciliation in the event pump. It avoids reading the runtime's
// reference-returning getter while another thread may be applying a change.
// It is read and written cross-thread: the settings Apply and the Debug tab
// write it on the render thread (the frontend drains its input queue there)
// while the pump reads it, and F11 writes it, on the main thread. Every access
// goes through g_graphics_snapshot_mutex so a reader always sees one whole
// config. The lock covers only the copy: never hold it across the renderer
// update or the graphics.json writer, which take their own locks.
std::mutex g_graphics_snapshot_mutex;
ultramodern::renderer::GraphicsConfig g_current_graphics{};

// The renderer's API is selected when it is constructed. Keep its last applied
// API separately so a later live-safe setting cannot smuggle a persisted,
// restart-only API choice into RT64's update queue. Set at startup, then accessed
// only by apply_graphics() under caller-side serialization.
ultramodern::renderer::GraphicsConfig g_live_graphics{};

// Read a key into `out`, keeping the existing (default) value when the key is
// missing or invalid. NLOHMANN_JSON_SERIALIZE_ENUM does NOT throw on an
// unrecognised string -- it silently maps it to the FIRST enumerator, which for
// several options (res/ar/rr/msaa) is not this port's default. Round-tripping the
// parsed value back to JSON detects that: a value that doesn't re-serialise to
// what we read was invalid, so the default is kept (and the user warned).
template <typename T>
void from_or_default(const nlohmann::json& j, const char* key, T& out) {
    auto it = j.find(key);
    if (it == j.end()) return;
    try {
        T parsed = it->get<T>();
        if (nlohmann::json(parsed) != *it) {
            LAMBO_LOG_WARN("config", "%s: invalid value %s -- keeping default\n",
                         key, it->dump().c_str());
            return;
        }
        out = parsed;
    } catch (const nlohmann::json::exception&) {
        LAMBO_LOG_WARN("config", "%s: wrong type -- keeping default\n", key);
    }
}

nlohmann::json graphics_config_json(const ultramodern::renderer::GraphicsConfig& c) {
    return nlohmann::json{
        {"res_option", c.res_option},
        {"wm_option", c.wm_option},
        {"hr_option", c.hr_option},
        {"api_option", c.api_option},
        {"ar_option", c.ar_option},
        {"msaa_option", c.msaa_option},
        {"rr_option", c.rr_option},
        {"hpfb_option", c.hpfb_option},
        {"rr_manual_value", c.rr_manual_value},
        {"ds_option", c.ds_option},
        {"developer_mode", c.developer_mode},
    };
}

nlohmann::json to_json(const ultramodern::renderer::GraphicsConfig& c) {
    std::lock_guard<std::mutex> lock(g_texture_mutex);
    const lambo::config::WindowSize size = lambo::config::window_size();
    nlohmann::json result = graphics_config_json(c);
    result.update({
        {"window_width", size.width},
        {"window_height", size.height},
        {"texture_pack", g_texture_pack},
        {"texture_dump", g_texture_dump},
        {"widescreen_fog_match", g_widescreen_fog_match.load()},
        {"widescreen_sky_match", g_widescreen_sky_match.load()},
        {"no_lod", g_no_lod.load()},
        {"race_cars", g_race_cars.load()},
        {"physics_rate", g_physics_rate.load()},
        {"native_tick_rate", g_native_tick_rate.load()},
        {"handling", handling_name(g_handling.load())},
        {"glancing_walls", g_glancing_walls.load()},
        {"arcade_time_bonus", arcade_time_bonus_name(g_arcade_time_bonus.load())},
        {"automatic_pit_stops", g_automatic_pit_stops.load()},
        {"remove_blue_hud_bar", g_remove_blue_hud_bar.load()},
        {"car_select_info", g_car_select_info.load()},
        {"tire_display", g_tire_display.load()},
        {"slip_rumble", g_slip_rumble.load()},
        {"no_lod_circuit", nlohmann::json::array({
            g_no_lod_circuit[0].load(), g_no_lod_circuit[1].load(),
            g_no_lod_circuit[2].load(), g_no_lod_circuit[3].load(),
            g_no_lod_circuit[4].load(), g_no_lod_circuit[5].load()})},
        {"fog_scale", g_fog_scale.load()},
        {"fog_scale_circuit", g_fog_scale_circuit},
        {"draw_distance", g_draw_distance.load()},
        {"draw_distance_circuit", g_draw_distance_circuit},
        {"camera_distance_scale", g_camera_distance_scale.load()},
        {"camera_height_scale", g_camera_height_scale.load()},
        {"camera_fov_add", g_camera_fov_add.load()},
        {"camera_dynamic_fov", g_camera_dynamic_fov.load()},
        {"camera_chase_dynamics", g_camera_chase_dynamics.load()},
        {"camera_shake_strength", g_camera_shake_strength.load()},
        {"camera_extra_views", g_camera_extra_views.load()},
        {"menu_stick_sensitivity", g_menu_stick_sensitivity.load()},
        {"rt_shadows", g_rt_shadows.load()},
        {"rt_shadow_rays", g_rt_shadow_rays.load()},
        {"rt_shadow_softness", g_rt_shadow_softness.load()},
        {"hdr", g_hdr.load()},
        {"hdr_paper_white", g_hdr_paper_white.load()},
        {"hdr_peak_brightness", g_hdr_peak_brightness.load()},
        {"hdr_highlights", g_hdr_highlights.load()},
        {"wdc_scenery_brightness", g_wdc_scenery_brightness.load()},
        {"show_launcher", g_show_launcher.load()},
        {"skip_copyright_screen", g_skip_copyright_screen.load()},
        {"post_motion_blur", g_post_motion_blur.load()},
        {"post_vignette", g_post_vignette.load()},
        {"rain_amount", g_rain_amount.load()},
        {"rain_droplets", g_rain_droplets.load()},
    });
    for (std::size_t i = 0; i < std::size(kVolumes); ++i) result[kVolumes[i]] = g_volumes[i].load();
    for (std::size_t i = 0; i < std::size(kNumbers); ++i) result[kNumbers[i].key] = lambo::config::number(lambo::config::Number(i));
    for (std::size_t i = 0; i < std::size(kChoices); ++i) result[kChoices[i].key] = kChoices[i].names[g_choices[i].load()];
    return result;
}

void from_json(const nlohmann::json& j, ultramodern::renderer::GraphicsConfig& c) {
    std::lock_guard<std::mutex> lock(g_texture_mutex);
    from_or_default(j, "res_option", c.res_option);
    from_or_default(j, "wm_option", c.wm_option);
    from_or_default(j, "hr_option", c.hr_option);
    from_or_default(j, "api_option", c.api_option);
    from_or_default(j, "ar_option", c.ar_option);
    from_or_default(j, "msaa_option", c.msaa_option);
    from_or_default(j, "rr_option", c.rr_option);
    from_or_default(j, "hpfb_option", c.hpfb_option);
    from_or_default(j, "rr_manual_value", c.rr_manual_value);
    from_or_default(j, "ds_option", c.ds_option);
    from_or_default(j, "developer_mode", c.developer_mode);
    // Fetched through the accessor so the pair is read under its lock, and
    // published in one go at the end of this function once the bounds check below
    // has had its say.
    lambo::config::WindowSize size = lambo::config::window_size();
    from_or_default(j, "window_width", size.width);
    from_or_default(j, "window_height", size.height);
    from_or_default(j, "texture_pack", g_texture_pack);
    from_or_default(j, "texture_dump", g_texture_dump);
    bool widescreen_fog_match = g_widescreen_fog_match.load();
    bool widescreen_sky_match = g_widescreen_sky_match.load();
    bool no_lod = g_no_lod.load();
    int race_cars = 6;
    int physics_rate = 30;
    int native_tick_rate = 30;
    std::string handling = kHandlingNames[0];
    bool glancing_walls = false;
    std::string arcade_time_bonus = kArcadeTimeBonusNames[0];
    bool automatic_pit_stops = false;
    bool remove_blue_hud_bar = false;
    bool car_select_info = false;
    bool tire_display = false;
    bool slip_rumble = false;
    std::array<bool, 6> no_lod_circuit{};
    for (size_t i = 0; i < no_lod_circuit.size(); ++i) {
        no_lod_circuit[i] = g_no_lod_circuit[i].load();
    }
    double fog_scale = g_fog_scale.load();
    double draw_distance = g_draw_distance.load();
    double camera_distance_scale = g_camera_distance_scale.load();
    double camera_height_scale = g_camera_height_scale.load();
    double camera_fov_add = g_camera_fov_add.load();
    double camera_dynamic_fov = 0.0, camera_shake_strength = 0.0;
    bool camera_chase_dynamics = false, camera_extra_views = false;
    double menu_stick_sensitivity = g_menu_stick_sensitivity.load();
    bool show_launcher = g_show_launcher.load();
    bool skip_copyright_screen = g_skip_copyright_screen.load();
    bool rt_shadows = g_rt_shadows.load();
    int rt_shadow_rays = g_rt_shadow_rays.load();
    double rt_shadow_softness = g_rt_shadow_softness.load();
    bool hdr = g_hdr.load();
    double hdr_paper_white = g_hdr_paper_white.load();
    int hdr_peak_brightness = g_hdr_peak_brightness.load();
    double hdr_highlights = g_hdr_highlights.load();
    double wdc_scenery_brightness = g_wdc_scenery_brightness.load();
    from_or_default(j, "widescreen_fog_match", widescreen_fog_match);
    from_or_default(j, "widescreen_sky_match", widescreen_sky_match);
    from_or_default(j, "no_lod", no_lod);
    from_or_default(j, "race_cars", race_cars);
    from_or_default(j, "physics_rate", physics_rate);
    from_or_default(j, "native_tick_rate", native_tick_rate);
    from_or_default(j, "handling", handling);
    from_or_default(j, "glancing_walls", glancing_walls);
    from_or_default(j, "arcade_time_bonus", arcade_time_bonus);
    from_or_default(j, "automatic_pit_stops", automatic_pit_stops);
    from_or_default(j, "remove_blue_hud_bar", remove_blue_hud_bar);
    from_or_default(j, "car_select_info", car_select_info);
    from_or_default(j, "tire_display", tire_display);
    from_or_default(j, "slip_rumble", slip_rumble);
    from_or_default(j, "no_lod_circuit", no_lod_circuit);
    from_or_default(j, "fog_scale", fog_scale);
    from_or_default(j, "fog_scale_circuit", g_fog_scale_circuit);
    from_or_default(j, "draw_distance", draw_distance);
    from_or_default(j, "draw_distance_circuit", g_draw_distance_circuit);
    from_or_default(j, "camera_distance_scale", camera_distance_scale);
    from_or_default(j, "camera_height_scale", camera_height_scale);
    from_or_default(j, "camera_fov_add", camera_fov_add);
    from_or_default(j, "camera_dynamic_fov", camera_dynamic_fov);
    from_or_default(j, "camera_chase_dynamics", camera_chase_dynamics);
    from_or_default(j, "camera_shake_strength", camera_shake_strength);
    from_or_default(j, "camera_extra_views", camera_extra_views);
    from_or_default(j, "menu_stick_sensitivity", menu_stick_sensitivity);
    from_or_default(j, "show_launcher", show_launcher);
    from_or_default(j, "skip_copyright_screen", skip_copyright_screen);
    from_or_default(j, "rt_shadows", rt_shadows);
    from_or_default(j, "rt_shadow_rays", rt_shadow_rays);
    from_or_default(j, "rt_shadow_softness", rt_shadow_softness);
    from_or_default(j, "hdr", hdr);
    from_or_default(j, "hdr_paper_white", hdr_paper_white);
    from_or_default(j, "hdr_peak_brightness", hdr_peak_brightness);
    from_or_default(j, "hdr_highlights", hdr_highlights);
    from_or_default(j, "wdc_scenery_brightness", wdc_scenery_brightness);
    for (std::size_t i = 0; i < std::size(kChoices); ++i) {
        std::string name = kChoices[i].names[0];
        from_or_default(j, kChoices[i].key, name);
        g_choices[i].store(parse_choice(kChoices[i], name));
    }
    double post_motion_blur = 0.0;
    bool post_vignette = false;
    from_or_default(j, "post_motion_blur", post_motion_blur);
    from_or_default(j, "post_vignette", post_vignette);
    g_post_motion_blur.store(clamp_or_zero(post_motion_blur, 1.0));
    g_post_vignette.store(post_vignette);
    for (std::size_t i = 0; i < std::size(kNumbers); ++i) {
        int value = kNumbers[i].normal;
        from_or_default(j, kNumbers[i].key, value);
        store_number(i, value);
    }
    for (std::size_t i = 0; i < std::size(kVolumes); ++i) {
        double share = 1.0;
        from_or_default(j, kVolumes[i], share);
        g_volumes[i].store(clamp_volume(share));
    }
    double rain_amount = kDefaultRainAmount;
    bool rain_droplets = true;
    from_or_default(j, "rain_amount", rain_amount);
    from_or_default(j, "rain_droplets", rain_droplets);
    g_rain_amount.store(clamp_rain_amount(rain_amount));
    g_rain_droplets.store(rain_droplets);
    g_widescreen_fog_match.store(widescreen_fog_match);
    g_widescreen_sky_match.store(widescreen_sky_match);
    g_no_lod.store(no_lod);
    g_race_cars.store(std::clamp(race_cars, 2, 16));
    g_physics_rate.store(snap_physics_rate(physics_rate));
    g_native_tick_rate.store(snap_physics_rate(native_tick_rate));
    g_handling.store(parse_handling(handling));
    g_glancing_walls.store(glancing_walls);
    g_arcade_time_bonus.store(parse_arcade_time_bonus(arcade_time_bonus));
    g_automatic_pit_stops.store(automatic_pit_stops);
    g_remove_blue_hud_bar.store(remove_blue_hud_bar);
    g_car_select_info.store(car_select_info);
    g_tire_display.store(tire_display);
    g_slip_rumble.store(slip_rumble);
    for (size_t i = 0; i < no_lod_circuit.size(); ++i) {
        g_no_lod_circuit[i].store(no_lod_circuit[i]);
    }
    g_fog_scale.store(fog_scale);
    g_draw_distance.store(draw_distance);
    g_camera_distance_scale.store(camera_distance_scale);
    g_camera_height_scale.store(camera_height_scale);
    g_camera_fov_add.store(camera_fov_add);
    g_camera_dynamic_fov.store(clamp_or_zero(camera_dynamic_fov, 20.0));
    g_camera_chase_dynamics.store(camera_chase_dynamics);
    g_camera_shake_strength.store(clamp_or_zero(camera_shake_strength, 1.0));
    g_camera_extra_views.store(camera_extra_views);
    g_menu_stick_sensitivity.store(menu_stick_sensitivity);
    g_show_launcher.store(show_launcher);
    g_skip_copyright_screen.store(skip_copyright_screen);
    g_rt_shadows.store(rt_shadows);
    g_rt_shadow_rays.store(snap_shadow_rays(rt_shadow_rays));
    g_rt_shadow_softness.store(clamp_shadow_softness(rt_shadow_softness));
    g_hdr.store(hdr);
    g_hdr_paper_white.store(std::clamp(hdr_paper_white, 80.0, 500.0));
    g_hdr_peak_brightness.store(snap_hdr_peak(hdr_peak_brightness));
    g_hdr_highlights.store(std::clamp(hdr_highlights, 0.0, 1.0));
    g_wdc_scenery_brightness.store(clamp_scenery_brightness(wdc_scenery_brightness));
    // Sanity-bound the size read from the file: below the N64 framebuffer is
    // useless, above 8K is a typo -- either way the window could not be created
    // and the port would run permanently headless, so reset to defaults instead.
    if (!window_size_in_bounds(size)) {
        LAMBO_LOG_WARN("config", "window %dx%d out of range -- using %dx%d\n",
                     size.width, size.height,
                     kDefaultWindowWidth, kDefaultWindowHeight);
        size = {kDefaultWindowWidth, kDefaultWindowHeight};
    }
    {
        std::lock_guard<std::mutex> size_lock(g_window_size_mutex);
        g_window_size = size;
    }
}

// Read graphics.json into cfg (merging over whatever cfg already holds).
enum class ReadResult { Missing, Ok, Unparseable };

ReadResult read_graphics_file(const std::filesystem::path& path,
                              ultramodern::renderer::GraphicsConfig& cfg) {
    std::ifstream in{path};
    if (!in.good()) return ReadResult::Missing;
    try {
        nlohmann::json j;
        in >> j;
        from_json(j, cfg);
        return ReadResult::Ok;
    } catch (const nlohmann::json::exception& e) {
        LAMBO_LOG_WARN("config", "%s unparseable (%s); using defaults IN MEMORY"
                     " -- file left untouched, fix or delete it\n",
                     path.string().c_str(), e.what());
        return ReadResult::Unparseable;
    }
}

std::filesystem::path graphics_json_path() {
    // Test/harness override: point at (or isolate to) an explicit file.
    if (const char* p = lambo::paths::profile_environment("LAMBO_GRAPHICS_CONFIG")) {
        return std::filesystem::path{p};
    }
    return lambo::config::app_config_dir() / kGraphicsFile;
}

bool write_graphics_json(const std::filesystem::path& path, const nlohmann::json& json) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out{path};
    if (!out.good()) {
        LAMBO_LOG_ERROR("config", "cannot write %s\n", path.string().c_str());
        return false;
    }
    out << json.dump(4) << "\n";
    out.flush();
    if (!out.good()) {
        LAMBO_LOG_ERROR("config", "write to %s FAILED (disk full / permissions?)"
                            " -- settings may not persist\n", path.string().c_str());
        return false;
    }
    return true;
}

// Merge a narrow update over the current file so menu interaction never removes
// hand-edited or forward-compatible graphics.json keys. A malformed file is left
// untouched so it remains recoverable by the user.
void save_graphics_updates_sync(const nlohmann::json& updates) {
    if (updates.empty()) return;
    std::lock_guard<std::mutex> file_lock(g_graphics_file_mutex);
    const std::filesystem::path path = graphics_json_path();
    nlohmann::json current;
    std::ifstream in{path};
    if (!in.good()) {
        // Startup creates a complete file synchronously. If it is removed while
        // the game is running, write the requested delta to an empty object.
        current = nlohmann::json::object();
    } else {
        try {
            in >> current;
            if (!current.is_object()) {
                LAMBO_LOG_WARN("config", "%s is not a JSON object; leaving it untouched\n",
                          path.string().c_str());
                return;
            }
        } catch (const nlohmann::json::exception& e) {
            LAMBO_LOG_WARN("config", "%s unparseable (%s); leaving it untouched\n",
                      path.string().c_str(), e.what());
            return;
        }
    }
    current.update(updates);
    write_graphics_json(path, current);
}

class GraphicsUpdateWriter {
public:
    GraphicsUpdateWriter() : worker_([this] { run(); }) {}

    ~GraphicsUpdateWriter() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        wake_.notify_one();
        worker_.join();
    }

    void enqueue(const nlohmann::json& updates) {
        if (updates.empty()) return;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pending_.update(updates);
        }
        wake_.notify_one();
    }

    void flush() {
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.notify_one();
        drained_.wait(lock, [this] { return pending_.empty() && !writing_; });
    }

private:
    void run() {
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            wake_.wait(lock, [this] { return stopping_ || !pending_.empty(); });
            if (stopping_ && pending_.empty()) break;
            nlohmann::json updates = std::move(pending_);
            pending_ = nlohmann::json::object();
            writing_ = true;
            lock.unlock();
            save_graphics_updates_sync(updates);
            lock.lock();
            writing_ = false;
            drained_.notify_all();
        }
        drained_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable drained_;
    nlohmann::json pending_ = nlohmann::json::object();
    bool writing_ = false;
    bool stopping_ = false;
    std::thread worker_;
};

GraphicsUpdateWriter& graphics_update_writer() {
    // Function-local lifetime ensures the worker is created only after startup has
    // configured the graphics snapshot and is joined during ordinary process exit.
    static GraphicsUpdateWriter writer;
    return writer;
}

void save_graphics_updates(const nlohmann::json& updates) {
    graphics_update_writer().enqueue(updates);
}

} // anonymous namespace

namespace lambo {
namespace config {

std::filesystem::path graphics_config_path() {
    return graphics_json_path();
}

std::filesystem::path app_config_dir() {
    return lambo::paths::app_config_dir();
}

ultramodern::renderer::GraphicsConfig default_graphics_config() {
    // Shared runtime defaults: window-scaled internal resolution,
    // widescreen Expand with the HUD clamped to 16:9, and RT64 frame
    // interpolation up to the display refresh rate (game logic stays at its
    // native 30Hz tick either way -- ultramodern's VI clock is fixed).
    ultramodern::renderer::GraphicsConfig cfg{};
    cfg.res_option = ultramodern::renderer::Resolution::Auto;
    cfg.wm_option = ultramodern::renderer::WindowMode::Windowed;
    cfg.hr_option = ultramodern::renderer::HUDRatioMode::Clamp16x9;
    cfg.api_option = ultramodern::renderer::GraphicsApi::Auto;
    cfg.ar_option = ultramodern::renderer::AspectRatio::Expand;
    cfg.msaa_option = ultramodern::renderer::Antialiasing::MSAA2X;
    cfg.rr_option = ultramodern::renderer::RefreshRate::Display;
    cfg.hpfb_option = ultramodern::renderer::HighPrecisionFramebuffer::Auto;
    cfg.rr_manual_value = 60;
    cfg.ds_option = kDsMultiplier1x;
    cfg.developer_mode = false;
    return cfg;
}

// Widescreen HUD geometry shifts no longer need a config-time gate:
// src/lambo_hud_widescreen.c derives them from lambo_ws_get_hud_rect_aspect_bits(), which
// is 0-travel (4/3) for any config where the rect pins don't move (non-Expand, 4:3 output,
// or hr_option Original) AND tracks runtime window resizes and the hr_option clamp -- none
// of which a load-time bool could capture. The old lambo_ws_hud_widescreen_active()
// (Expand + Clamp16x9) has been removed.

ultramodern::renderer::GraphicsConfig load_and_apply_graphics(
    std::optional<ultramodern::renderer::WindowMode> startup_window_mode) {
    capture_environment_overrides();
    ultramodern::renderer::GraphicsConfig cfg = default_graphics_config();
    const std::filesystem::path path = graphics_json_path();
    const ReadResult r = read_graphics_file(path, cfg);
    if (r == ReadResult::Missing && lambo::handheld::detected()) {
        // First start only: from then on the saved file is the player's.
        LAMBO_LOG_INFO("config", "handheld PC: starting with fullscreen, 1280x800 and dynamic resolution\n");
        cfg.wm_option = ultramodern::renderer::WindowMode::Fullscreen;
        cfg.rr_option = ultramodern::renderer::RefreshRate::Display;
        g_choices[std::size_t(Choice::DynamicResolution)].store(1);
        std::lock_guard<std::mutex> lock(g_window_size_mutex);
        g_window_size = {lambo::handheld::kWidth, lambo::handheld::kHeight};
    }

    // Write the merged config back so the on-disk file is always complete and
    // editable (new keys appear with their defaults after an upgrade) -- but NEVER
    // overwrite a file that failed to parse: a hand-edit typo must stay recoverable,
    // not be replaced by defaults.
    if (r != ReadResult::Unparseable) {
        save_graphics(cfg);
    }
    if (startup_window_mode) cfg.wm_option = *startup_window_mode;
    ultramodern::renderer::set_graphics_config(cfg);
    {
        std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);
        g_current_graphics = cfg;
    }
    g_live_graphics = cfg;
    lambo::settings::changed();
    LAMBO_LOG_INFO("config", "graphics config: %s\n", paths::path_to_utf8(path).c_str());
    nlohmann::json active = to_json(cfg);
    active.erase("texture_pack"); // folders are private
    active.erase("texture_dump");
    LAMBO_LOG_INFO("config", "active settings: %s\n", active.dump().c_str());
    return cfg;
}

void merge_settings(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);
    nlohmann::json merged = to_json(g_current_graphics);
    merged.update(nlohmann::json::parse(text));
    from_json(merged, g_current_graphics);
    ultramodern::renderer::set_graphics_config(g_current_graphics);
    lambo::settings::changed();
}

ultramodern::renderer::GraphicsConfig current_graphics() {
    std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);
    return g_current_graphics;
}

void apply_graphics(const ultramodern::renderer::GraphicsConfig& cfg, bool apply_live) {
    ultramodern::renderer::GraphicsConfig before;
    {
        std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);
        before = g_current_graphics;
        g_current_graphics = cfg;
    }
    nlohmann::json updates = nlohmann::json::object();
    if (before.res_option != cfg.res_option) updates["res_option"] = cfg.res_option;
    if (before.wm_option != cfg.wm_option) updates["wm_option"] = cfg.wm_option;
    if (before.hr_option != cfg.hr_option) updates["hr_option"] = cfg.hr_option;
    if (before.api_option != cfg.api_option) updates["api_option"] = cfg.api_option;
    if (before.ar_option != cfg.ar_option) updates["ar_option"] = cfg.ar_option;
    if (before.msaa_option != cfg.msaa_option) updates["msaa_option"] = cfg.msaa_option;
    if (before.rr_option != cfg.rr_option) updates["rr_option"] = cfg.rr_option;
    if (before.hpfb_option != cfg.hpfb_option) updates["hpfb_option"] = cfg.hpfb_option;
    if (before.rr_manual_value != cfg.rr_manual_value) updates["rr_manual_value"] = cfg.rr_manual_value;
    if (before.ds_option != cfg.ds_option) updates["ds_option"] = cfg.ds_option;
    if (before.developer_mode != cfg.developer_mode) updates["developer_mode"] = cfg.developer_mode;
    if (apply_live) {
        auto live_cfg = cfg;
        live_cfg.api_option = g_live_graphics.api_option;
        ultramodern::renderer::set_graphics_config(live_cfg);
        g_live_graphics = live_cfg;
    }
    lambo::settings::changed();
    save_graphics_updates(updates);
}

void update_saved_window_mode(ultramodern::renderer::WindowMode wm) {
    // Publish the window mode directly. from_json also changes enhancement
    // arrays that the game and render threads can read during an F11 press.
    {
        std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);
        g_current_graphics.wm_option = wm;
    }
    lambo::settings::changed();
    save_graphics_updates({{"wm_option", wm}});
}

// The Debug tab owns this toggle (it is a diagnostic overlay, not a graphics
// setting), but the value is a GraphicsConfig field, so update the same
// locked snapshot an Apply would. Leaving it stale would make a later
// Graphics Apply -- which starts from current_graphics() -- silently write the
// pre-Debug value back to graphics.json and undo the user's choice.
bool developer_mode() {
    std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);
    return g_current_graphics.developer_mode;
}

void set_developer_mode(bool enabled) {
    // Restart-only, like the API option: persist the value and the locked
    // snapshot, but do not push it into the renderer's live config queue. RT64
    // latches developer mode when the context is constructed.
    {
        std::lock_guard<std::mutex> lock(g_graphics_snapshot_mutex);
        g_current_graphics.developer_mode = enabled;
    }
    lambo::settings::changed();
    save_graphics_updates({{"developer_mode", enabled}});
}

void save_graphics(const ultramodern::renderer::GraphicsConfig& cfg) {
    save_graphics_updates_sync(to_json(cfg));
}

void flush_pending_graphics_updates() {
    graphics_update_writer().flush();
}

WindowSize window_size() {
    std::lock_guard<std::mutex> lock(g_window_size_mutex);
    return g_window_size;
}

// Env var wins over the JSON key so a headless capture run can point at a scratch
// directory without editing (and re-saving) the user's graphics.json.
static std::string path_from_env_or(const char* env, const std::string& fallback) {
    if (const char* v = std::getenv(env)) {
        return v;
    }
    return fallback;
}

std::string texture_pack_path() {
    std::lock_guard<std::mutex> lock(g_texture_mutex);
    return path_from_env_or("LAMBO_TEXTURE_PACK", g_texture_pack);
}

std::string texture_dump_dir() {
    std::lock_guard<std::mutex> lock(g_texture_mutex);
    return path_from_env_or("LAMBO_TEXTURE_DUMP", g_texture_dump);
}

// LAMBO_FOG_MATCH_1P=1/0 overrides the JSON key for headless capture/testing.
bool widescreen_fog_match() {
    if (g_environment.fog_match) return *g_environment.fog_match;
    return g_widescreen_fog_match.load();
}

void set_widescreen_fog_match(bool enabled) {
    g_widescreen_fog_match.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"widescreen_fog_match", enabled}});
}

// LAMBO_SKY_MATCH_1P=1/0 overrides the JSON key for headless capture/testing.
bool widescreen_sky_match() {
    if (g_environment.sky_match) return *g_environment.sky_match;
    return g_widescreen_sky_match.load();
}

void set_widescreen_sky_match(bool enabled) {
    g_widescreen_sky_match.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"widescreen_sky_match", enabled}});
}

int race_cars() { return g_race_cars.load(); }

void set_race_cars(int count) {
    count = std::clamp(count, 2, 16);
    g_race_cars.store(count);
    lambo::settings::changed();
    save_graphics_updates({{"race_cars", count}});
}

int physics_rate() {
    if (g_environment.physics_rate) return snap_physics_rate(int(*g_environment.physics_rate));
    return g_physics_rate.load();
}

void set_physics_rate(int hertz) {
    hertz = snap_physics_rate(hertz);
    g_physics_rate.store(hertz);
    lambo::settings::changed();
    save_graphics_updates({{"physics_rate", hertz}});
}

int native_tick_rate() {
    if (g_environment.native_tick_rate) return snap_physics_rate(int(*g_environment.native_tick_rate));
    return g_native_tick_rate.load();
}

void set_native_tick_rate(int hertz) {
    hertz = snap_physics_rate(hertz);
    g_native_tick_rate.store(hertz);
    lambo::settings::changed();
    save_graphics_updates({{"native_tick_rate", hertz}});
}

Handling handling() { return g_handling.load(); }

void set_handling(Handling value) {
    g_handling.store(value);
    lambo::settings::changed();
    save_graphics_updates({{"handling", handling_name(value)}});
}

bool glancing_walls() { return g_glancing_walls.load(); }

void set_glancing_walls(bool enabled) {
    g_glancing_walls.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"glancing_walls", enabled}});
}

ArcadeTimeBonus arcade_time_bonus() { return g_arcade_time_bonus.load(); }

void set_arcade_time_bonus(ArcadeTimeBonus value) {
    const auto index = static_cast<std::size_t>(value);
    if (index >= std::size(kArcadeTimeBonusNames)) value = ArcadeTimeBonus::Hard;
    g_arcade_time_bonus.store(value);
    lambo::settings::changed();
    save_graphics_updates({{"arcade_time_bonus", arcade_time_bonus_name(value)}});
}

int arcade_checkpoint_bonus() { return int(g_arcade_time_bonus.load()) * 2; }

bool automatic_pit_stops() {
    return g_automatic_pit_stops.load();
}

void set_automatic_pit_stops(bool enabled) {
    g_automatic_pit_stops.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"automatic_pit_stops", enabled}});
}

bool remove_blue_hud_bar() {
    return g_remove_blue_hud_bar.load();
}

void set_remove_blue_hud_bar(bool enabled) {
    g_remove_blue_hud_bar.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"remove_blue_hud_bar", enabled}});
}

bool car_select_info() {
    return g_car_select_info.load();
}

void set_car_select_info(bool enabled) {
    g_car_select_info.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"car_select_info", enabled}});
}

bool tire_display() {
    return g_tire_display.load();
}

void set_tire_display(bool enabled) {
    g_tire_display.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"tire_display", enabled}});
}

bool slip_rumble() {
    return g_slip_rumble.load();
}

void set_slip_rumble(bool enabled) {
    g_slip_rumble.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"slip_rumble", enabled}});
}

// LAMBO_NO_LOD=1/0 overrides the JSON key for headless capture/testing.
bool no_lod() {
    if (g_environment.no_lod) return *g_environment.no_lod;
    return g_no_lod.load();
}

void set_no_lod(bool enabled) {
    g_no_lod.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"no_lod", enabled}});
}

// Per-circuit refinement of no_lod (see lambo_config.h). No env var: the JSON
// array is the only knob, since per-circuit toggling is a user-facing choice,
// not a headless test parameter. The function returns the global no_lod for an
// out-of-range circuit so a stale array length never disables PVS synth
// wholesale.
bool no_lod_circuit(int circuit) {
    if (circuit < 0 || circuit >= (int)g_no_lod_circuit.size()) return no_lod();
    return g_no_lod_circuit[(size_t)circuit].load();
}

void set_no_lod_circuit(int circuit, bool enabled) {
    if (circuit < 0 || circuit >= (int)g_no_lod_circuit.size()) return;
    g_no_lod_circuit[(size_t)circuit].store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"no_lod_circuit", nlohmann::json::array({
        g_no_lod_circuit[0].load(), g_no_lod_circuit[1].load(),
        g_no_lod_circuit[2].load(), g_no_lod_circuit[3].load(),
        g_no_lod_circuit[4].load(), g_no_lod_circuit[5].load()})}});
}

// LAMBO_FOG_SCALE=<float> overrides both JSON keys for headless capture/testing.
double fog_scale(int circuit) {
    double s;
    if (g_environment.fog_scale) {
        s = *g_environment.fog_scale;
    } else {
        s = g_fog_scale.load();
        if (circuit >= 0 && circuit < (int)g_fog_scale_circuit.size()) {
            s *= g_fog_scale_circuit[(size_t)circuit];
        }
    }
    if (s < 0.0) s = 0.0;
    if (s > 8.0) s = 8.0;
    return s;
}

double global_fog_scale() {
    return g_fog_scale.load();
}

void set_global_fog_scale(double scale) {
    if (scale < 0.0) scale = 0.0;
    if (scale > 8.0) scale = 8.0;
    g_fog_scale.store(scale);
    lambo::settings::changed();
    save_graphics_updates({{"fog_scale", scale}});
}

// LAMBO_DRAW_DISTANCE=<float> overrides both JSON keys for capture/testing.
// Returns 0.0 for "unlimited"; positive values are clamped to [0.1, 100] (100x the
// shortest authored radius already exceeds any cross-track distance).
double draw_distance(int circuit) {
    double s;
    if (g_environment.draw_distance) {
        s = *g_environment.draw_distance;
    } else {
        s = g_draw_distance.load();
        if (circuit >= 0 && circuit < (int)g_draw_distance_circuit.size()) {
            s *= g_draw_distance_circuit[(size_t)circuit];
        }
    }
    if (s <= 0.0) return 0.0;
    if (s < 0.1) s = 0.1;
    if (s > 100.0) s = 100.0;
    return s;
}

bool rt_shadows() {
    if (g_environment.rt_shadows) return *g_environment.rt_shadows;
    return g_rt_shadows.load();
}

void set_rt_shadows(bool enabled) {
    g_rt_shadows.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"rt_shadows", enabled}});
}

int rt_shadow_rays() {
    return g_rt_shadow_rays.load();
}

void set_rt_shadow_rays(int rays) {
    g_rt_shadow_rays.store(snap_shadow_rays(rays));
    lambo::settings::changed();
    save_graphics_updates({{"rt_shadow_rays", g_rt_shadow_rays.load()}});
}

double rt_shadow_softness() {
    return g_rt_shadow_softness.load();
}

void set_rt_shadow_softness(double degrees) {
    g_rt_shadow_softness.store(clamp_shadow_softness(degrees));
    lambo::settings::changed();
    save_graphics_updates({{"rt_shadow_softness", g_rt_shadow_softness.load()}});
}

bool hdr() {
    if (g_environment.hdr) return *g_environment.hdr;
    return g_hdr.load();
}

void set_hdr(bool enabled) {
    g_hdr.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"hdr", enabled}});
}

double hdr_paper_white() {
    return g_hdr_paper_white.load();
}

void set_hdr_paper_white(double nits) {
    g_hdr_paper_white.store(std::clamp(nits, 80.0, 500.0));
    lambo::settings::changed();
    save_graphics_updates({{"hdr_paper_white", g_hdr_paper_white.load()}});
}

int hdr_peak_brightness() {
    return g_hdr_peak_brightness.load();
}

void set_hdr_peak_brightness(int nits) {
    g_hdr_peak_brightness.store(snap_hdr_peak(nits));
    lambo::settings::changed();
    save_graphics_updates({{"hdr_peak_brightness", g_hdr_peak_brightness.load()}});
}

const NumberRange& number_range(Number which) {
    return kNumbers[std::size_t(which)];
}

int number(Number which) {
    return number_range(which).normal + g_numbers[std::size_t(which)].load();
}

void set_number(Number which, int value) {
    store_number(std::size_t(which), value);
    lambo::settings::changed();
    save_graphics_updates({{number_range(which).key, number(which)}});
}

double volume(Volume which) {
    return g_volumes[std::size_t(which)].load();
}

void set_volume(Volume which, double share) {
    g_volumes[std::size_t(which)].store(clamp_volume(share));
    lambo::settings::changed();
    save_graphics_updates({{kVolumes[std::size_t(which)], volume(which)}});
}

double rain_amount() {
    return g_rain_amount.load();
}

void set_rain_amount(double share) {
    g_rain_amount.store(clamp_rain_amount(share));
    lambo::settings::changed();
    save_graphics_updates({{"rain_amount", g_rain_amount.load()}});
}

bool rain_droplets() {
    return g_rain_droplets.load();
}

void set_rain_droplets(bool on) {
    g_rain_droplets.store(on);
    lambo::settings::changed();
    save_graphics_updates({{"rain_droplets", on}});
}

double wdc_scenery_brightness() {
    return g_wdc_scenery_brightness.load();
}

void set_wdc_scenery_brightness(double share) {
    g_wdc_scenery_brightness.store(clamp_scenery_brightness(share));
    lambo::settings::changed();
    save_graphics_updates({{"wdc_scenery_brightness", g_wdc_scenery_brightness.load()}});
}

double hdr_highlights() {
    return g_hdr_highlights.load();
}

void set_hdr_highlights(double strength) {
    g_hdr_highlights.store(std::clamp(strength, 0.0, 1.0));
    lambo::settings::changed();
    save_graphics_updates({{"hdr_highlights", g_hdr_highlights.load()}});
}

std::span<const char* const> choice_names(Choice setting) {
    return kChoices[std::size_t(setting)].names;
}

int choice(Choice setting) {
    return g_choices[std::size_t(setting)].load();
}

void set_choice(Choice setting, int value) {
    const NamedChoice& known = kChoices[std::size_t(setting)];
    if (value < 0 || value >= int(known.names.size())) value = 0;
    g_choices[std::size_t(setting)].store(value);
    lambo::settings::changed();
    save_graphics_updates({{known.key, known.names[value]}});
}

double post_motion_blur() {
    return g_post_motion_blur.load();
}

void set_post_motion_blur(double share) {
    g_post_motion_blur.store(clamp_or_zero(share, 1.0));
    lambo::settings::changed();
    save_graphics_updates({{"post_motion_blur", g_post_motion_blur.load()}});
}

bool post_vignette() {
    return g_post_vignette.load();
}

void set_post_vignette(bool on) {
    g_post_vignette.store(on);
    lambo::settings::changed();
    save_graphics_updates({{"post_vignette", on}});
}

double global_draw_distance() {
    return g_draw_distance.load();
}

void set_global_draw_distance(double scale) {
    if (scale > 0.0 && scale < 0.1) scale = 0.1;
    if (scale > 100.0) scale = 100.0;
    g_draw_distance.store(scale <= 0.0 ? 0.0 : scale);
    lambo::settings::changed();
    save_graphics_updates({{"draw_distance", g_draw_distance.load()}});
}

// LAMBO_CAMERA_DISTANCE_SCALE=<float> overrides the JSON key for capture/testing.
// Multiplier on the authored camera distance; 1.0 = stock, 0.5 = half as far.
double camera_distance_scale() {
    double v;
    if (g_environment.camera_distance) {
        v = *g_environment.camera_distance;
    } else {
        v = g_camera_distance_scale.load();
    }
    if (v < 0.2) v = 0.2;
    if (v > 3.0) v = 3.0;
    return v;
}

void set_camera_distance_scale(double v) {
    if (v < 0.2) v = 0.2;
    if (v > 3.0) v = 3.0;
    g_camera_distance_scale.store(v);
    lambo::settings::changed();
    save_graphics_updates({{"camera_distance_scale", v}});
}

// LAMBO_CAMERA_HEIGHT_SCALE=<float> overrides the JSON key for capture/testing.
// Multiplier on the authored eye-height offset; 1.0 = stock.
double camera_height_scale() {
    double v;
    if (g_environment.camera_height) {
        v = *g_environment.camera_height;
    } else {
        v = g_camera_height_scale.load();
    }
    if (v < 0.2) v = 0.2;
    if (v > 3.0) v = 3.0;
    return v;
}

void set_camera_height_scale(double v) {
    if (v < 0.2) v = 0.2;
    if (v > 3.0) v = 3.0;
    g_camera_height_scale.store(v);
    lambo::settings::changed();
    save_graphics_updates({{"camera_height_scale", v}});
}

// LAMBO_CAMERA_FOV_ADD=<float> overrides the JSON key for capture/testing.
// Delta degrees on top of each layout's authored FOV; bounded so a typo can't
// produce a degenerate projection (guPerspective cot(fovy/2) blows up near 0).
double camera_fov_add() {
    double v;
    if (g_environment.camera_fov) {
        v = *g_environment.camera_fov;
    } else {
        v = g_camera_fov_add.load();
    }
    if (v < -20.0) v = -20.0;
    if (v > 60.0) v = 60.0;
    return v;
}

void set_camera_fov_add(double v) {
    if (v < -20.0) v = -20.0;
    if (v > 60.0) v = 60.0;
    g_camera_fov_add.store(v);
    lambo::settings::changed();
    save_graphics_updates({{"camera_fov_add", v}});
}

double camera_dynamic_fov() {
    return g_environment.camera_dynamic_fov ? clamp_or_zero(*g_environment.camera_dynamic_fov, 20.0)
                                            : g_camera_dynamic_fov.load();
}
void set_camera_dynamic_fov(double degrees) {
    degrees = clamp_or_zero(degrees, 20.0);
    g_camera_dynamic_fov.store(degrees);
    lambo::settings::changed();
    save_graphics_updates({{"camera_dynamic_fov", degrees}});
}

bool camera_chase_dynamics() {
    return g_environment.camera_chase_dynamics.value_or(g_camera_chase_dynamics.load());
}
void set_camera_chase_dynamics(bool on) {
    g_camera_chase_dynamics.store(on);
    lambo::settings::changed();
    save_graphics_updates({{"camera_chase_dynamics", on}});
}

double camera_shake_strength() {
    return g_environment.camera_shake_strength ? clamp_or_zero(*g_environment.camera_shake_strength, 1.0)
                                               : g_camera_shake_strength.load();
}
void set_camera_shake_strength(double share) {
    share = clamp_or_zero(share, 1.0);
    g_camera_shake_strength.store(share);
    lambo::settings::changed();
    save_graphics_updates({{"camera_shake_strength", share}});
}

bool camera_extra_views() {
    return g_environment.camera_extra_views.value_or(g_camera_extra_views.load());
}
void set_camera_extra_views(bool on) {
    g_camera_extra_views.store(on);
    lambo::settings::changed();
    save_graphics_updates({{"camera_extra_views", on}});
}

// LAMBO_MENU_STICK_SENSITIVITY=<float> overrides the JSON key for capture/testing.
// Multiplier on the parsed pad stick byte inside the pre-race menu routine only;
// 1.0 = stock, and values <= 1.0 are a no-op. Bounded so a typo cannot exceed the
// signed-byte pad domain (the native clamps to +/-127 anyway).
double menu_stick_sensitivity() {
    double v;
    if (g_environment.menu_stick) {
        v = *g_environment.menu_stick;
    } else {
        v = g_menu_stick_sensitivity.load();
    }
    if (!(v > 1.0)) return 1.0;
    if (v > 2.5) v = 2.5;
    return v;
}

void set_menu_stick_sensitivity(double v) {
    if (!(v > 1.0)) v = 1.0;
    if (v > 2.5) v = 2.5;
    g_menu_stick_sensitivity.store(v);
    lambo::settings::changed();
    save_graphics_updates({{"menu_stick_sensitivity", v}});
}

bool show_launcher() {
    return g_show_launcher.load();
}

void set_show_launcher(bool enabled) {
    g_show_launcher.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"show_launcher", enabled}});
}

bool skip_copyright_screen() {
    return g_skip_copyright_screen.load();
}

void set_skip_copyright_screen(bool enabled) {
    g_skip_copyright_screen.store(enabled);
    lambo::settings::changed();
    save_graphics_updates({{"skip_copyright_screen", enabled}});
}

void set_texture_pack_path(const std::string& path) {
    { std::lock_guard lock(g_texture_mutex); g_texture_pack = path; }
    lambo::settings::changed();
    save_graphics_updates({{"texture_pack", path}});
}

void set_texture_dump_dir(const std::string& path) {
    { std::lock_guard lock(g_texture_mutex); g_texture_dump = path; }
    lambo::settings::changed();
    save_graphics_updates({{"texture_dump", path}});
}

void set_window_size(WindowSize size) {
    if (!window_size_in_bounds(size)) return;
    {
        std::lock_guard<std::mutex> lock(g_window_size_mutex);
        g_window_size = size;
    }
    // Persist outside the lock: the writer thread takes g_texture_mutex (and this
    // lock again) while serialising, so holding it here would risk a deadlock.
    lambo::settings::changed();
    save_graphics_updates({{"window_width", size.width}, {"window_height", size.height}});
}

} // namespace config
} // namespace lambo
