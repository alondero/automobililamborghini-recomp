// Named values shown for settings that are saved as plain numbers or lists.
// The settings overlay and the game's own OPTIONS screens offer the same names,
// so both read them here. The saved keys belong to lambo_config.
#pragma once
#include <array>
#include <cstdint>
#include <iterator>

#include "lambo_config.h"
#include "../guest/option_ids.h"

namespace lambo::choices {

// Common desktop resolutions for the windowed-mode size picker (16:9 plus
// legacy 16:10/4:3 favourites). The resolved size stays in graphics.json
// (window_width/window_height); a picker only writes it.
struct WindowPreset { uint32_t value; int width; int height; };
inline constexpr auto kWindowPresets = [] {
#define LAMBO_WINDOW_PRESET(width, height) WindowPreset{0, width, height},
    std::array presets{LAMBO_WINDOW_SIZES(LAMBO_WINDOW_PRESET)};
#undef LAMBO_WINDOW_PRESET
    for (uint32_t i = 0; i < presets.size(); ++i) presets[i].value = i;
    return presets;
}();
inline constexpr uint32_t kWindowPresetCustom = uint32_t(kWindowPresets.size());
static_assert(kWindowPresetCustom == WINDOW_SIZE_CUSTOM);

inline uint32_t window_preset_from_size(int width, int height) {
    for (const auto& preset : kWindowPresets)
        if (preset.width == width && preset.height == height) return preset.value;
    return kWindowPresetCustom;
}

// Track detail is one choice over two saved keys: no_lod (the master switch) and
// no_lod_circuit (six entries). A hand-edited circuit list matches neither named
// level and is Custom.
enum class TrackDetail : uint32_t { Original, Enhanced, Maximum, Custom };
static_assert(uint32_t(TrackDetail::Custom) == TRACK_DETAIL_CUSTOM);
inline constexpr std::array<bool, 6> kEnhancedCircuits{true, true, true, false, false, false};
inline constexpr std::array<bool, 6> kMaximumCircuits{true, true, true, true, true, true};

inline std::array<bool, 6> saved_circuits() {
    std::array<bool, 6> circuits{};
    for (int i = 0; i < 6; ++i) circuits[i] = lambo::config::no_lod_circuit(i);
    return circuits;
}

inline bool is_custom(const std::array<bool, 6>& circuits) {
    return circuits != kEnhancedCircuits && circuits != kMaximumCircuits;
}

inline TrackDetail track_detail() {
    if (!lambo::config::no_lod()) return TrackDetail::Original;
    const auto circuits = saved_circuits();
    if (circuits == kEnhancedCircuits) return TrackDetail::Enhanced;
    if (circuits == kMaximumCircuits) return TrackDetail::Maximum;
    return TrackDetail::Custom;
}

inline void set_track_detail(TrackDetail detail, const std::array<bool, 6>& custom) {
    // Original leaves the list alone: the master switch already disables it.
    if (detail != TrackDetail::Original) {
        const auto& circuits = detail == TrackDetail::Enhanced ? kEnhancedCircuits :
            detail == TrackDetail::Maximum ? kMaximumCircuits : custom;
        for (int i = 0; i < 6; ++i) lambo::config::set_no_lod_circuit(i, circuits[i]);
    }
    lambo::config::set_no_lod(detail != TrackDetail::Original);
}

// Named draw distances. The saved draw_distance multiplier may hold any other
// number, which is Custom.
struct DrawDistancePreset { uint32_t value; const char* key; const char* name; double scale; };
inline constexpr DrawDistancePreset kDrawDistances[] = {
    {0, "Original", "Original", 1.0}, {1, "Far", "Far", 1.5},
    {2, "VeryFar", "Very far", 3.0}, {3, "Unlimited", "Unlimited", 0.0},
};
inline constexpr uint32_t kDrawDistanceCustom = uint32_t(std::size(kDrawDistances));
static_assert(kDrawDistanceCustom == DRAW_DISTANCE_CUSTOM);

inline uint32_t draw_distance_choice() {
    const double scale = lambo::config::global_draw_distance();
    for (const auto& preset : kDrawDistances)
        if (preset.scale == scale || (preset.scale == 0.0 && scale < 0.0)) return preset.value;
    return kDrawDistanceCustom;
}

inline void set_draw_distance_choice(uint32_t choice, double custom) {
    double scale = custom;
    for (const auto& preset : kDrawDistances)
        if (preset.value == choice) scale = preset.scale;
    lambo::config::set_global_draw_distance(scale);
}

} // namespace lambo::choices
