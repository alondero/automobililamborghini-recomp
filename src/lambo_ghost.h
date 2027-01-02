#pragma once
// A lap of Time Trial that can be driven against: every update of one car, and what the
// driver pressed, in a small file that players can share. docs/ghosts-and-replay.md
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lambo_course.h"
#include "lambo_pose.h"

namespace lambo::ghost {

inline constexpr int kVersion = 1;
inline constexpr const char* kExtension = ".ghost";
inline constexpr int kModels = 24;
inline constexpr int kLongestLap = 10 * 60;     // seconds

struct Header {
    course::Key course;
    int model = 0;              // of the game's 24: eight cars in three colours
    std::string car, driver;    // as shown to the player
    int ticks = 0;              // the lap time in 60ths of a second
    int updates_per_second = 30;
    std::string handling;       // the setting's name
    bool operator==(const Header&) const = default;
};
struct Sample {
    pose::Pose pose;
    std::uint16_t buttons = 0;
    std::int8_t stick_x = 0, stick_y = 0;
    bool operator==(const Sample&) const = default;
};
struct Ghost {
    Header header;
    std::vector<Sample> samples; // the first at the start of the lap, the last at its end
    bool operator==(const Ghost&) const = default;
};

std::string write(const Ghost& ghost);
// Nothing, and the cause for the player, for a file that is damaged, cut short, of another
// version or not a ghost at all. Files come from other players: no byte is trusted.
std::optional<Ghost> read(std::string_view bytes, std::string& problem);
std::optional<Ghost> open_file(const std::filesystem::path& path, std::string& problem);
std::optional<Header> read_header(std::string_view bytes, std::string& problem);

// The car after so many seconds of the lap; its last place after the end.
pose::Pose at(const Ghost& ghost, double seconds);
double length(const Ghost& ghost);              // seconds
// How far this car is behind the ghost, in seconds; negative in front of it. Nothing where
// the ghost never was at that part of the lap. The first lap of a race starts some metres
// before the line, where the progress is that of the end of a lap.
std::optional<double> gap(const Ghost& ghost, double seconds, float progress, bool before_line);

std::string file_name(const Header& header);    // without characters that a system refuses
std::string time_text(int ticks);               // 1:23.45

// One file of the player's folder.
struct Item {
    std::filesystem::path path;
    Header header;
    bool imported = false;      // from another player; never the personal best
};
std::vector<Item> list(const std::filesystem::path& folder); // by course, then by time
// The fastest of the player's own laps of this course, or nothing.
const Item* best(const std::vector<Item>& items, const course::Key& course);

// Saves a lap and keeps the folder small: kKept laps of a course stay, the fastest. The
// cause of a failure, or nothing. `path` names the file when it stayed.
inline constexpr int kKept = 20;
std::string store(const std::filesystem::path& folder, const Ghost& ghost, std::filesystem::path& path);
std::string import(const std::filesystem::path& folder, const std::filesystem::path& file, std::filesystem::path& path);

// Which ghost the player picked for a course: the file's name, or nothing. Kept in
// chosen.json of the folder. Any thread; the game reads it when a race starts.
std::string chosen(const std::filesystem::path& folder, const course::Key& course);
std::string choose(const std::filesystem::path& folder, const course::Key& course, const std::string& name);

// The running game, in lambo_ghost_runtime.cpp.
std::filesystem::path folder();
void finish_saving();       // waits for a lap that is being written

} // namespace lambo::ghost
