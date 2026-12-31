#pragma once
// Weather and time of day: which one a race has, and what it does to the light. Plain
// arithmetic; src/lambo_weather_runtime.cpp connects it to a race. docs/weather.md.
#include <array>
#include <cstdint>

namespace lambo::weather {

enum class Choice { Original, Sunset, Night, Wet, WetNight, Changing, Count };
// A championship round has its own choice or follows the race setting.
enum class RoundChoice { Same, Original, Sunset, Night, Wet, WetNight, Changing, Count };
enum class RainStyle { Off, Retro, Modern };       // numbered as src/lambo_rain_runtime.cpp reads them

inline constexpr int kRounds = 12;                 // a custom championship has no more

struct Rain { RainStyle style = RainStyle::Modern; int percent = 70; bool droplets = true; };
struct Settings {
    Choice race = Choice::Original;
    std::array<RoundChoice, kRounds> rounds{};
    Rain rain;
};

// `round` counts from 1. Unknown modes and rounds keep the original weather.
Choice resolve(const Settings& settings, int race_mode, int players, int round);

// The weather at one moment. warm and dark go from 0 to 1 and are between them only while
// a changing race goes from day to sunset to night.
struct State {
    float warm = 0, dark = 0;
    bool wet = false;
    bool operator==(const State&) const = default;
};
State state_of(Choice choice, float race_done);    // race_done from 0 to 1

struct Fog {
    int near_plane, far_plane, red, green, blue;
    bool operator==(const Fog&) const = default;
};
Fog fog(const Fog& track, const State& state);

// One sky over another; share is how much of the upper one shows.
enum class Sky { Day, Storm, Sunset, Night };      // Day is the circuit's own
struct SkyMix { Sky below = Sky::Day, above = Sky::Day; float share = 0; };
SkyMix sky(const State& state);
float sun_height(const State& state);              // share of the height that the game gives it

// The colour that the 3D picture is multiplied with, and the strength of the headlights.
struct Light { bool changed = false; std::array<float, 3> ambient{1, 1, 1}; float lamps = 0; };
Light light(const State& state);

// Values of the computer drivers for the ones in the game's tables.
float ai_turn_speed(float authored, const State& state);
int ai_mistake_ticks(int authored, const State& state);
constexpr int ai_throttle_cap(const State& state) { return state.wet ? 60 : 100; }

std::uint32_t rain_word(const Rain& rain, const State& state); // 0 when it does not rain

// The weather of the running race, on the game thread. The port's own setting goes before
// a mod that registered with lambo_mod_gameplay.h. Kept in src/lambo_mod_gameplay.cpp.
struct Now { bool chosen = false; State state; };  // chosen in the settings of the port
Now now(std::uint8_t* rdram);
void set_chosen(const State& state, std::uint32_t rain);
void clear_chosen();

} // namespace lambo::weather
