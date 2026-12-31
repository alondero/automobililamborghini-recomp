#pragma once
// The car screen as a showroom: camera, turntable, engine and light, and what the
// overlay shows. The guest side is guest/showroom.c. docs/showroom.md.
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "lambo_car_paint.h"

namespace lambo::showroom {

struct Input {
    float turn = 0, tilt = 0;           // -1 to 1; right and up positive
    float drag_x = 0, drag_y = 0;       // pixels of a mouse drag since the last update
    float wheel = 0;                    // notches; away from the player positive
    bool close_up = false, rev = false; // held
};

// Where the camera stands and how the car turns. One step is one game update.
class Stage {
public:
    Stage() = default;
    Stage(float yaw, float pitch) : yaw_(yaw), pitch_(pitch) {}
    void step(const Input& input, float seconds);
    std::array<float, 3> eye() const;   // metres from the car's middle
    float turntable() const { return turn_; } // degrees, 0 to 360
    float distance() const { return distance_; }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
private:
    float yaw_ = 32, pitch_ = 9, zoom_ = 0, distance_ = 6.7f; // zoom from 0 to 1
    float yaw_speed_ = 0, pitch_speed_ = 0;
    float turn_ = 0, turn_speed_ = 1, idle_ = 100;
};

// An engine that is out of gear. Silent until it is first revved.
class RevEngine {
public:
    void step(bool held, float idle_rpm, float redline_rpm, float seconds);
    void stop() { *this = {}; }
    bool running() const { return gain_ > 0; }
    float rpm() const { return rpm_; }
    float throttle() const { return throttle_; }
    float gain() const { return gain_; }        // 0 to 1
private:
    float rpm_ = 0, throttle_ = 0, gain_ = 0, idle_for_ = 0, cut_ = 0;
};

struct Item {
    enum Kind { Value, Button, Previous, Next } kind = Button;
    std::string text;
    bool selected = false, available = true;
};
struct Snapshot {
    bool valid = false;
    int player = 0, players = 1;                // from 0
    int category = 0, difficulty = 0;
    bool mph = false;
    float shown = 0;                            // 0 while the screen comes and goes, then 1
    std::vector<Item> items;                    // in the order of the game's list
    bool engine_offered = false;
    float rpm = 0, redline = 1;                 // rpm is 0 while the engine is off
};
Snapshot latest();                              // any thread

// The game's car screen is open and this port draws it.
inline std::atomic_bool screen_open{false};
inline bool active() { return screen_open.load(std::memory_order_acquire); } // any thread
// Main thread. The stick belongs to the player who is choosing.
int choosing_player();
void publish_stick(float x, float y);           // right and down positive
void drag(float x, float y);
void wheel(float notches);

struct Lamp { std::array<float, 3> position, direction; float range, cone; };
inline constexpr int kLamps = 3;
struct Hall {
    std::array<float, 3> ambient{};
    std::array<float, 3> color{};
    float gain = 0;
    std::array<Lamp, kLamps> lamps{};
};
Hall hall(float shown);
std::shared_ptr<const lambo::paint::Scene> reflections(); // of the hall, on cars; null while they are off

void tick(std::uint8_t* rdram);                 // game thread, before the guest draws
bool draws(std::uint8_t* rdram);                // game thread: does this frame show the hall?
float shown();                                  // game thread
void fix_view(const char* text);                // game thread, for test runs: as in LAMBO_CAMERA_ORBIT

} // namespace lambo::showroom
