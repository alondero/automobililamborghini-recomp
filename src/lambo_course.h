#pragma once
// Which course a race is on, and whether the world is drawn as in a mirror. Lap records
// and ghosts are kept for each of these. docs/race-modes.md
#include <atomic>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>

namespace lambo::course {

struct Key {
    std::string track;          // "circuit-1", or "wdc-" and the title of an imported course
    bool reversed = false, mirrored = false;
    int physics_rate = 30;      // the one that the race uses, which is never below the next
    int tick_rate = 30;         // native_tick_rate
    auto operator<=>(const Key&) const = default;
};
std::string text(const Key& key);           // "circuit-1", "circuit-1/reverse/mirror/60hz/60ticks"
std::string title(const Key& key);          // for the player
std::string track_of(int circuit, const std::string& imported_title); // circuit from 0
bool track_exists(const std::string& track); // whether it can be a Key::track at all
// A lap record of the game itself has room for these courses only.
bool has_own_slot(const Key& key);

// Game thread. The loaded race, with the rates that it began with. The player can change
// them on the way, so a lap and a race have their own key, or none when they had several.
Key now(std::uint8_t* rdram);
std::optional<Key> of_lap(std::uint8_t* rdram, int player); // the lap being driven; player from 0
std::optional<Key> of_race(std::uint8_t* rdram);
void lap_over(std::uint8_t* rdram, int player);

// True while a mirrored race is on the screen. Any thread.
inline std::atomic<bool> mirrored{false};

void tick(std::uint8_t* rdram);             // game thread, each update
} // namespace lambo::course
