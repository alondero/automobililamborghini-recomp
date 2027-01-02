// Persistent user-facing graphics configuration. The file schema and ownership
// are documented in docs/configuration.md.
//
// Same model as Zelda64Recomp: ultramodern owns the GraphicsConfig struct and the
// renderer reacts to set_graphics_config(); the PORT owns persistence. We persist a
// graphics.json in a per-user config directory using the NLOHMANN_JSON_SERIALIZE_ENUM
// mappings ultramodern ships in ultramodern/config.hpp, so the on-disk vocabulary
// ("Expand", "Display", "MSAA4X", ...) matches the peer ports.
#ifndef LAMBO_CONFIG_H
#define LAMBO_CONFIG_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

#include "ultramodern/config.hpp"

namespace lambo {
namespace config {

// Pinned RecompFrontend encodes Off=0, X2=2 and X4=4; the port uses 1 for 1x.
// RT64 clamps ds_option to at least 1, so this port value behaves like Off.
inline constexpr uint32_t kDsMultiplier1x = 1;

// Per-user persistent config directory (created on demand):
//   Windows: %LOCALAPPDATA%\LamborghiniRecomp
//   else:    $XDG_CONFIG_HOME/LamborghiniRecomp (or ~/.config/LamborghiniRecomp)
// Portable mode: an empty portable.txt next to the executable,
// the --portable flag, or LAMBO_PORTABLE=1 keeps everything next to the game
// instead (see lambo_paths.h).
std::filesystem::path app_config_dir();

// Absolute path of the live graphics.json (honours the LAMBO_GRAPHICS_CONFIG
// override), for user-facing messages that tell people what file to edit.
std::filesystem::path graphics_config_path();

// The enhancement-oriented defaults this port ships with (widescreen Expand,
// display-rate interpolated rendering, window-scaled internal resolution).
ultramodern::renderer::GraphicsConfig default_graphics_config();

// Load graphics.json (falling back to defaults for missing/invalid keys), apply it
// via ultramodern::renderer::set_graphics_config, and write the merged file back so
// users always have a complete, editable file on disk. Returns the applied config.
// Call before starting game/render threads: this also captures their launch-time
// environment overrides. Reloading while those threads run is unsupported.
ultramodern::renderer::GraphicsConfig load_and_apply_graphics(
    std::optional<ultramodern::renderer::WindowMode> startup_window_mode = std::nullopt);

// Snapshot/apply helpers for the settings overlay. apply_graphics() persists the
// changed fields and, unless apply_live is false, updates RT64 through ultramodern's
// config action queue. API selection is startup-only, so its callers pass false.
// current_graphics() and developer_mode() can read the snapshot concurrently
// with writes. Callers must serialize apply_graphics(), update_saved_window_mode(),
// and set_developer_mode() with one another, including any preceding snapshot
// read and edit. The frontend mutex provides this serialization in production
// so renderer updates and persistence requests follow snapshot publication order.
ultramodern::renderer::GraphicsConfig current_graphics();

// Changes the settings in a JSON object of graphics.json keys, live and unsaved. For
// automated captures; throws nlohmann::json::exception when the text is not JSON.
void merge_settings(const std::string& json);
void apply_graphics(const ultramodern::renderer::GraphicsConfig& cfg, bool apply_live = true);

// Persist known fields without removing unrelated graphics.json keys. Runtime
// updates are coalesced onto a background writer; this waits for that writer and
// is primarily useful before shutdown and in deterministic tests.
void save_graphics(const ultramodern::renderer::GraphicsConfig& cfg);
void flush_pending_graphics_updates();

// Persist a runtime window-mode change (F11 / Alt+Enter) in the locked snapshot.
void update_saved_window_mode(ultramodern::renderer::WindowMode wm);

// Requested window size for windowed mode (from graphics.json; defaults 1600x900,
// chosen 16:9 so AspectRatio::Expand actually widens on first launch). Read once
// by SDL_CreateWindow at startup and again by the main-thread pump on every
// frame, so a size picked in the menu resizes the window without a restart (see
// src/lambo_window_resize.h for the rule and the states that defer a request).
// This pair is published under its own lock because the settings Apply writes it
// on the render thread while the pump reads it on the main thread. The
// GraphicsConfig snapshot returned by current_graphics() has its own lock.
struct WindowSize { int width; int height; };
WindowSize window_size();

// RT64 developer overlay. graphics.json key "developer_mode" (default false).
// Read once when the render context is built at startup, so a change is
// persisted immediately but only takes effect on the next launch. The Debug
// settings tab owns the toggle (see src/ui/lambo_frontend_settings.cpp); the
// value itself stays in graphics.json next to the other renderer fields.
bool developer_mode();
void set_developer_mode(bool enabled);

// Startup launcher gate: false = auto-boot directly into game with in-game
// configuration overlay available via Menu/Back/Guide/Esc; true = show launcher.
// graphics.json key "show_launcher" (default false), overridable by LAMBO_LAUNCHER=1/0.
bool show_launcher();
void set_show_launcher(bool enabled);

// Skip the game's copyright screen and open the PRESS START title screen
// directly. graphics.json key "skip_copyright_screen" (default false). The
// guest asks when it enters the copyright screen, so a change takes effect at
// the next boot or reset.
bool skip_copyright_screen();
void set_skip_copyright_screen(bool enabled);

// RT64 texture-replacement paths. Both are extra graphics.json string keys
// (empty = feature off), overridable by env var for headless capture/testing:
//   texture_pack  / LAMBO_TEXTURE_PACK  -- directory or .rtz to auto-load at startup.
//                                          Compatibility override only. Players install
//                                          and enable packs in the Mods tab, so the
//                                          Graphics tab no longer offers this control.
//                                          The key is still read, written back unchanged
//                                          and loaded at highest priority, so an existing
//                                          value keeps working until it is cleared.
//                                          set_texture_pack_path() is the only writer and
//                                          has no UI caller: it exists so the key can be
//                                          cleared (pass "") to migrate to Mods.
//   texture_dump  / LAMBO_TEXTURE_DUMP  -- directory RT64 writes every used texture to
//                                          (raw TMEM/RDRAM dumps; decode with
//                                          tools/decode_dump.py). Enables headless dump
//                                          without the F1 developer overlay.
std::string texture_pack_path();
std::string texture_dump_dir();
void set_texture_pack_path(const std::string& path);
void set_texture_dump_dir(const std::string& path);
// Persist the requested window size. Applied live: the window owner in main.cpp
// reads window_size() on its own thread and resizes the window, so this returns
// before SDL is touched.
void set_window_size(WindowSize size);

// Widen the dense 3P/4P split-screen fog to the 1P window/colour.
// graphics.json key "widescreen_fog_match" (default true), overridable by
// LAMBO_FOG_MATCH_1P=1/0. The rewrite still self-gates on player count >= 3.
bool widescreen_fog_match();
void set_widescreen_fog_match(bool enabled);

// Draw the sky panorama in 3P/4P split screen like 1P/2P.
// graphics.json key "widescreen_sky_match" (default true), overridable by
// LAMBO_SKY_MATCH_1P=1/0. Only flips a branch that 1P/2P already take.
bool widescreen_sky_match();
void set_widescreen_sky_match(bool enabled);

// Total cars in the next single-player race/session, including the player.
int race_cars();
void set_race_cars(int count);

// Physics steps per second (docs/physics-rate.md). Applied live from the next game
// update. graphics.json key "physics_rate": 30 (default, the original game), 60 or
// 120, overridable by LAMBO_PHYSICS_RATE. Other numbers snap to the nearest choice.
inline constexpr int kPhysicsRates[] = {30, 60, 120};
// The nearest choice. Each doubles the last, so this is also log2 of the steps in an
// update.
constexpr int physics_rate_index(int hertz) {
    int index = 0;
    while (index < 2 && hertz >= (kPhysicsRates[index] + kPhysicsRates[index + 1]) / 2) ++index;
    return index;
}
int physics_rate();
void set_physics_rate(int hertz);

// How often a race reads the controls and moves the cars, each second
// (docs/native-tick-rate.md). Applied live from the next game update. graphics.json key
// "native_tick_rate": the numbers of physics_rate, default 30, overridable by
// LAMBO_NATIVE_TICK_RATE. The car physics is never slower than this.
int native_tick_rate();
void set_native_tick_rate(int hertz);

// Opt-in car tuning, for human players only and applied live. graphics.json keys
// "handling" ("original", "grip" or "loose", default "original") and "glancing_walls"
// (default false).
enum class Handling { Original, Grip, Loose };
Handling handling();
void set_handling(Handling value);
bool glancing_walls();
void set_glancing_walls(bool enabled);

// Extra time added at each Arcade checkpoint. Hard is the original game,
// Moderate adds 2 seconds and Easy adds 4. Persisted as arcade_time_bonus in
// graphics.json with the names below.
enum class ArcadeTimeBonus { Hard, Moderate, Easy };
ArcadeTimeBonus arcade_time_bonus();
void set_arcade_time_bonus(ArcadeTimeBonus value);
int arcade_checkpoint_bonus();

// Opt-in assistance for the pit-stop stick mini-games. Applied live, persisted
// as automatic_pit_stops in graphics.json; default false.
bool automatic_pit_stops();
void set_automatic_pit_stops(bool enabled);

// Hide the decorative blue race HUD strip. Applied live, persisted as
// remove_blue_hud_bar in graphics.json; default false (original HUD).
bool remove_blue_hud_bar();
void set_remove_blue_hud_bar(bool enabled);

// Experimental slide feedback; persistent as slip_rumble, default off.
bool slip_rumble();
void set_slip_rumble(bool enabled);

// Show a car info card on the car-select screen. Applied live, persisted as
// car_select_info in graphics.json; default false (original screen).
bool car_select_info();
void set_car_select_info(bool enabled);

// Show each tire's condition in races with pit stops. Applied live, persisted
// as tire_display in graphics.json; default false (original HUD).
bool tire_display();
void set_tire_display(bool enabled);

// Remove the ROM's per-mode LOD reductions: emit each track
// segment's scenery layer in 2P-4P races like 1P does. graphics.json key
// "no_lod" (default true), overridable by LAMBO_NO_LOD=1/0.
bool no_lod();
void set_no_lod(bool enabled);

// Per-circuit refinement of no_lod: the full-track walk (PVS synth) is what fixes
// the cross-track distance pop-in, but on the pro tracks it surfaces
// back-of-buildings / cross-track geometry the track authors relied on the
// authored PVS rows to hide. Ship-safe default: pro tracks (3-5) ship with the
// PVS synth OFF (N64-style authoring); basic tracks (0-2) ship with it ON (modern
// pop-in fix). The radius cull and the 2P+ scenery sub-DL stay gated on the
// global no_lod() so distance culling and 2P scenery work on all 6 tracks.
// graphics.json key "no_lod_circuit" (array of 6 bools, default [true, true, true,
// false, false, false]).
bool no_lod_circuit(int circuit);
void set_no_lod_circuit(int circuit, bool enabled);

// Fog density multiplier applied to every fog moveword in the frame DL: 1.0 =
// authored fog, 0.0 = no fog, values in between thin the fog uniformly without
// moving its onset distance. graphics.json keys "fog_scale" (global, default 1.0)
// and "fog_scale_circuit" (array of 6 per-circuit multipliers, default all 1.0,
// multiplied with the global -- lets a hazy city track be cleared individually).
// LAMBO_FOG_SCALE=<float> overrides the whole computation for capture/testing.
double fog_scale(int circuit);
double global_fog_scale();
void set_global_fog_scale(double scale);

// Chase-camera + FOV sense-of-speed knobs (opt-in: every default is the ROM's
// authored value, so stock presentation needs no configuration).
//
//   camera_distance_scale -- multiplier on the race camera's authored distance
//       from the car. The ROM keeps that distance as a per-player s16 (900 for
//       the standard chase cam, written by the game's own camera logic) and
//       multiplies it by a unit view vector every frame (consumers are the mul.s
//       at 0x80033E5C / 0x80033ED8 in func_80032450, now guest/race_camera.c). 0.6 = 40%
//       closer. Overrides apply during player countdowns and driving; intro and
//       demo/attract sequences retain their authored camera values.
//   camera_height_scale   -- multiplier on the authored eye-height offset. The ROM
//       adds a per-camera-mode table value (s16) to the car's Y every frame
//       (consumer add.s at 0x80034A08, now guest/race_camera.c); 0.5 = half as high, so
//       the ground plane streaks past faster.
//   camera_fov_add        -- degrees added to each layout's authored perspective
//       FOV (1P races 40, 2P halves 20, 3P/4P 32, special cameras 52). Applied
//       uniformly at all five guPerspective call sites in func_800030F8. The
//       scene builder's forward view-cone cull constant (ROM double 0.886,
//       0x8008D8C0/C8) is widened to match, so peripheral geometry does not
//       pop in when the rendered frustum outgrows the authored cone.
//
// graphics.json keys "camera_distance_scale" / "camera_height_scale" /
// "camera_fov_add", overridable by LAMBO_CAMERA_DISTANCE_SCALE /
// LAMBO_CAMERA_HEIGHT_SCALE / LAMBO_CAMERA_FOV_ADD for capture/testing. The float-bit
// helpers the recompiled hook text calls live in src/lambo_camera.cpp.
double camera_distance_scale();
void set_camera_distance_scale(double v);
double camera_height_scale();
void set_camera_height_scale(double v);
double camera_fov_add();
void set_camera_fov_add(double v);

// Camera movement with the car (src/lambo_camera_dynamics.h). All off is the
// original camera. graphics.json keys have the names of the getters; each has a
// LAMBO_ override in capitals for capture and tests.
//   camera_dynamic_fov    -- degrees that top speed adds to the view, 0 to 20
//   camera_chase_dynamics -- the chase camera gives way to acceleration and drift
//   camera_shake_strength -- share of the shake from kerbs, landings and walls
//   camera_extra_views    -- hood and bumper views in the view cycle
double camera_dynamic_fov();
void set_camera_dynamic_fov(double degrees);
bool camera_chase_dynamics();
void set_camera_chase_dynamics(bool on);
double camera_shake_strength();
void set_camera_shake_strength(double share);
bool camera_extra_views();
void set_camera_extra_views(bool on);

// Opt-in menu-navigation stick sensitivity (issue #238). Multiplies the parsed
// pad stick byte inside the ROM's pre-race menu routine func_800427D4 only; the
// race steering path is a different consumer and never sees it. 1.0 = the ROM's
// authored behaviour and a byte-for-byte no-op, so stock is the default; range
// (1.0, 2.5]. graphics.json key "menu_stick_sensitivity", overridable by
// LAMBO_MENU_STICK_SENSITIVITY for headless capture/testing. The guest menu
// handler reads this setting through src/lambo_guest_settings.cpp.
double menu_stick_sensitivity();
void set_menu_stick_sensitivity(double v);

// Draw-distance multiplier applied (while no_lod is on) to the authored per-circuit
// segment-cull radii the scene builder tests visibility-list entries against.
// 1.0 = the N64 radii, larger = see further, 0 (or negative) = unlimited: the whole
// track subject only to the per-frame view-cone tests. Unlimited shows geometry the
// track authors never meant to be visible (distant segments floating with nothing
// in between), hence the finite default. graphics.json keys "draw_distance"
// (global, default 1.5) and "draw_distance_circuit" (array of 6 per-circuit
// multipliers, default all 1.0, multiplied with the global).
// LAMBO_DRAW_DISTANCE=<float> overrides the whole computation for capture/testing.
double draw_distance(int circuit);
double global_draw_distance();
void set_global_draw_distance(double scale);

// Optional ray-traced sun shadows (docs/rt-shadows.md). Pre-alpha and on the
// Debug tab: expect bugs and lighting issues. Off = Original native shadows,
// the default. When on, a scene replaces the native car overlay only
// after its light, receiver coverage and GPU resources are ready; everything
// else, including unsupported scenes and devices, stays native. Settings apply
// to tasks produced afterwards; queued tasks keep their own snapshot.
// graphics.json keys "rt_shadows" (bool, default false; LAMBO_RT_SHADOWS=1/0
// overrides for capture/testing), "rt_shadow_rays" (4, 8 or 16, default 8) and
// "rt_shadow_softness" (authored sun angular radius in degrees, 0 = hard
// shadows, clamped to 0..5, default 0.5).
bool rt_shadows();
void set_rt_shadows(bool enabled);
int rt_shadow_rays();
void set_rt_shadow_rays(int rays);
double rt_shadow_softness();
void set_rt_shadow_softness(double degrees);

// How bright imported World Driver Championship scenery is drawn, 0..1. At 0 it
// looks as that game shows it, without video gamma; at 1 it gets the same gamma as
// Lamborghini's own art. graphics.json key "wdc_scenery_brightness", default 0.8.
// Applies live.
double wdc_scenery_brightness();
void set_wdc_scenery_brightness(double share);

// Optional HDR display output (docs/hdr.md). Off by default; RT64 keeps the
// normal output whenever the display does not offer HDR. Changes apply live.
// graphics.json keys "hdr" (bool, default false; LAMBO_HDR=1/0 overrides),
// "hdr_paper_white" (nits for normal white and the HUD, clamped to 80..500,
// default 200), "hdr_peak_brightness" (nits, 0 = use what the display reports,
// otherwise snapped to the nearest menu choice) and "hdr_highlights" (how much
// of the range above paper white bright areas use, clamped to 0..1, default 0.5).
inline constexpr int kHdrPeakChoices[] = {0, 400, 600, 800, 1000, 1500, 2000, 4000};
bool hdr();
void set_hdr(bool enabled);
double hdr_paper_white();
void set_hdr_paper_white(double nits);
int hdr_peak_brightness();
void set_hdr_peak_brightness(int nits);
double hdr_highlights();
void set_hdr_highlights(double strength);

// Settings with named values. graphics.json stores the name. The first value is the
// default, and an unknown name is the default too. It is also the original game, but for
// EngineSound: the detailed engines were on before the setting existed (docs/engine-audio.md).
// CustomMusic only matters once the player has put files in place. RainStyle and the rounds only
// shape a weather that the player has chosen.
enum class Choice {
    ToneMap, // "post_tonemap"
    Bloom,   // "post_bloom"
    CarReflections, // "car_reflections"
    ModernVfx, // "modern_vfx"
    DynamicResolution, // "dynamic_resolution"
    PerformanceOverlay, // "performance_overlay"
    EngineSound, // "engine_sound"; read at launch
    HudStyle, // "hud_style"; enum hud_style of guest/hud_style.h
    CustomMusic, // "custom_music"; does nothing without files (docs/music.md)
    EnvironmentSounds, // "environment_sounds" (docs/environment-audio.md)
    TunnelEcho, // "tunnel_echo"
    ExhaustPops, // "exhaust_pops"
    QuickRestart, // "quick_restart" (docs/quick-restart.md)
    Showroom, // "showroom" (docs/showroom.md)
    RearViewMirror, // "rear_view_mirror" (docs/rear-view-mirror.md)
    AiPaceMode, // "ai_pace_mode"; enum rival_pace_mode of guest/rival_options.h
    Slipstream, // "slipstream" (docs/rivals.md)
    GridOrder, // "grid_order"; GridOrder of lambo_rivals.h
    ReverseCircuits, // "reverse_circuits"; 1 opens them all (docs/race-modes.md)
    Mirrored, // "mirrored"; the whole race as in a mirror (docs/race-modes.md)
    TimeTrialGhost, // "time_trial_ghost" (docs/ghosts-and-replay.md)
    RaceReplay, // "race_replay"; the replay and the photo mode (docs/ghosts-and-replay.md)
    Weather, // "weather"; Choice of lambo_weather.h
    RainStyle, // "rain_style"
    WeatherRound1, // "weather_round_1" to "weather_round_12"; RoundChoice of lambo_weather.h
    WeatherRound12 = WeatherRound1 + 11,
    Count
};
std::span<const char* const> choice_names(Choice setting);
int choice(Choice setting); // An index in choice_names.
void set_choice(Choice setting, int value);

// Whole numbers with limits, stored under their own names. The default is the original game.
// Changes apply live.
enum class Number {
    AiSkill, // "ai_skill": percent, 50 to 120, default 100 (docs/rivals.md)
    Count
};
struct NumberRange { const char* key; int normal, least, most; };
const NumberRange& number_range(Number which);
int number(Number which);
void set_number(Number which, int value);

// Volumes from 0 to 1, stored as "main_volume" and so on; 1 is the default. They scale what the
// game's own volume settings leave. Changes apply live.
enum class Volume { Main, Music, Engine, Environment, Count };
double volume(Volume which);
void set_volume(Volume which, double share);

// Weather and time of day (docs/weather.md); changes apply live.
//   rain_amount   -- how much rain, 0.1 to 1, default 0.7
//   rain_droplets -- drops and streaks on the camera, on by default
constexpr Choice weather_round(int index) { return Choice(int(Choice::WeatherRound1) + index); } // from 0
double rain_amount();
void set_rain_amount(double share);
bool rain_droplets();
void set_rain_droplets(bool on);

// Effects on the finished 3D picture (docs/post-processing.md). They leave the HUD and
// the menus alone. Off by default; changes apply live.
//   post_motion_blur -- share of the full blur at top speed, 0 to 1
//   post_vignette    -- darker corners
double post_motion_blur();
void set_post_motion_blur(double share);
bool post_vignette();
void set_post_vignette(bool on);

} // namespace config
} // namespace lambo

#endif

