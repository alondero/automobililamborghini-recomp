#pragma once

#include "lambo_wdc_scene.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace lambo::wdc {

inline constexpr unsigned course_count = 58;
inline constexpr unsigned track_rows = 25;
inline constexpr unsigned stations = 452;
inline constexpr unsigned waypoint_count = 306;
inline constexpr unsigned spawn_count = 16;
inline constexpr unsigned map_size = 3200;
inline constexpr char cache_filename[] = "wdc-courses.bin";

// The cache stores only the variable part of each course, in logical N64 byte
// order. Collision topology and other stock fields are resolved when racing.
struct CourseGeometry {
    std::array<char, 32> title{};
    std::array<uint8_t, (stations + track_rows) * 32> vertices{};
    std::array<uint8_t, track_rows * 4> row_origins{};
    std::array<uint8_t, track_rows * 8> row_residuals{};
    std::array<uint8_t, waypoint_count * 8> waypoints{};
    std::array<uint8_t, spawn_count * 28> grid{};
    std::array<uint8_t, map_size> minimap{};
    uint8_t map_percent = 100;
};
struct Course : CourseGeometry {
    Scene scene;
};
using Catalog = std::array<Course, course_count>;

enum class State { Missing, Invalid, Disabled, Enabled };
struct Profile {
    State state = State::Missing;
    std::unique_ptr<Catalog> catalog;
};

// Empty string means success. Progress starts at zero (validation), then
// reports the number of completed courses. Returning false cancels publication.
using Progress = std::function<bool(unsigned)>;
std::string prepare(const std::filesystem::path& profile, const std::filesystem::path& rom,
                    const Progress& progress = {});
Profile read_profile(const std::filesystem::path& profile);
std::string set_enabled(const std::filesystem::path& profile, bool enabled);

} // namespace lambo::wdc
