#pragma once
// The instant replay and the photo mode: the race as it was, seen from other cameras.
// The places of every car are kept for each update, and nothing is simulated again.
// This part knows no guest memory. docs/ghosts-and-replay.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "lambo_pose.h"
#include "lambo_race_snapshot.h"
#include "lambo_vfx.h"

namespace lambo::viewer {

inline constexpr int kUpdatesPerSecond = 30;
inline constexpr std::size_t kLongest = 10 * 60 * kUpdatesPerSecond; // the last ten minutes

struct Entry {
    int object = -1;        // in the game's table of cars
    int racer = 0;          // its record, 1 to 16
    int category = 0;
    bool player = false;
    std::string name;
    bool operator==(const Entry&) const = default;
};
// What the modern effects were told in one update.
struct Effects {
    std::vector<std::pair<int, vfx::Car>> cars; // with their place in the array of a step
    std::vector<vfx::Touch> touches;
    bool wet = false;
};
struct Frame {
    std::vector<pose::Pose> cars;           // in the order of the entries
    std::shared_ptr<const Effects> effects; // may be missing
};

class Tape {
public:
    void begin(std::vector<Entry> entries);
    void clear() { begin({}); }
    void add(Frame frame);          // ignored when it has another number of cars
    void cut(std::size_t size);     // forgets what came after; a saved state was loaded
    const std::vector<Entry>& entries() const { return entries_; }
    const std::deque<Frame>& frames() const { return frames_; }
    std::size_t size() const { return frames_.size(); }
    std::size_t total() const { return total_; } // with the forgotten start of a long race
    pose::Pose at(std::size_t car, double time) const; // in updates from the first kept one
private:
    std::vector<Entry> entries_;
    std::deque<Frame> frames_;
    std::size_t total_ = 0;
};

enum class Mode { Off, Replay, Photo };
enum class Camera { Trackside, Chase, Orbit, Hood, Count };
const char* name(Camera camera);
inline constexpr std::array kSpeeds{0.25, 0.5, 1.0};

// Centimetres and degrees, as the game has them.
using Vec = std::array<float, 3>;
struct Shot {
    Vec eye{}, target{};
    float roll = 0;         // clockwise
    float view = 40;        // the height of the picture as an angle
    bool hood = false;      // fixed to the car; eye and target are not used
    bool above_ground = false; // the eye's height is over the ground at its place
};

// The N64 controller. The stick goes from -1 to 1, right and up.
enum Button : std::uint16_t {
    kA = 0x8000, kB = 0x4000, kZ = 0x2000, kStart = 0x1000, kUp = 0x0800, kDown = 0x0400, kLeft = 0x0200, kRight = 0x0100,
    kL = 0x0020, kR = 0x0010, kCUp = 0x0008, kCDown = 0x0004, kCLeft = 0x0002, kCRight = 0x0001
};
struct Input { std::uint16_t held = 0; float x = 0, y = 0; };

struct Photo {
    enum Row { View, Tilt, Blur, kRows };
    float yaw = 0, pitch = 0, distance = 500;
    Vec pan{};
    float view = 40, tilt = 0;
    int blur = 0;           // 0 to 10
    int row = View;
    bool panel = true;
};

// The places beside the road where the trackside cameras stand, by part of the lap.
class Trackside {
public:
    void build(const race::Course& course);
    bool empty() const { return stands_.empty(); }
    int stand_for(float x, float z) const;  // metres; the camera for a car there
    Vec place(int stand) const;             // centimetres; y is the height over the ground
    std::uint32_t revision() const { return revision_; }
private:
    struct Stand { float x = 0, z = 0; };
    std::vector<race::CoursePoint> line_;
    std::vector<Stand> stands_;
    std::vector<int> stand_of_;             // by point of the line
    std::uint32_t revision_ = ~0u;
};

class Viewer {
public:
    void open(Mode mode, const Tape& tape, int car, std::uint16_t held);
    void close() { mode_ = Mode::Off; }
    // One update of the game. `mirrored` when the picture shows left as right.
    void step(const Input& input, const Tape& tape, const race::Course* course, bool mirrored);

    Mode mode() const { return mode_; }
    bool leaving() const { return leaving_; }       // the player is done
    bool take_shutter() { return std::exchange(shutter_, false); }
    double time() const { return time_; }
    bool playing() const { return playing_ && mode_ == Mode::Replay; }
    double rate() const { return playing() ? kSpeeds[std::size_t(speed_)] : 0; }
    int speed() const { return speed_; }
    Camera camera() const { return camera_; }
    int car() const { return car_; }
    const Photo& photo() const { return photo_; }
    const Shot& shot() const { return shot_; }
    bool bar() const { return !playing() || quiet_ < 4 * kUpdatesPerSecond; } // the controls, which leave a picture that runs
    bool cut() const { return cut_; }               // nothing of the picture before fits this one
private:
    void step_replay(std::uint16_t pressed, const Input& input, const Tape& tape);
    void step_photo(std::uint16_t pressed, const Input& input);
    void enter_photo(const Tape& tape);
    Shot aim(const Tape& tape, const race::Course* course);

    Mode mode_ = Mode::Off, from_ = Mode::Off;
    bool leaving_ = false, shutter_ = false, cut_ = false, playing_ = true;
    double time_ = 0;
    int speed_ = 2, car_ = 0, stand_ = -1, repeat_ = 0, quiet_ = 0;
    Camera camera_ = Camera::Trackside;
    float orbit_yaw_ = 30, orbit_pitch_ = 14;
    std::uint16_t held_ = 0;
    Photo photo_;
    Shot shot_;
    Trackside trackside_;
};

// What the page over the picture shows. Any thread.
struct Status {
    Mode mode = Mode::Off;
    bool offered = false;   // the race is over and a replay can start
    bool playing = false;
    bool bar = true;
    int speed = 2;
    double seconds = 0, length = 0;
    std::string camera, car;
    Photo photo;
    std::string saved;      // the last picture's file name or a problem, for some seconds
    bool flash = false;     // in the moment of a picture
};
Status status();
bool on_screen();           // the replay or the photo mode

// Game thread; lambo_replay_viewer_runtime.cpp.
bool enabled();             // the setting race_replay
bool watching();
float field_of_view();      // of the picture that is being drawn, or 0 when the game decides
bool from_hood();
float speed();              // km/h of the watched car as it is played, for the blur of speed
void record_effects(const std::array<vfx::Car, vfx::kCars>& cars, const std::vector<vfx::Touch>& touches, bool wet);
// The effects as they were at the time that is shown; `ahead` is the share of the next update.
const vfx::Effects& shown_effects(float& ahead);

} // namespace lambo::viewer

// Game thread: after each update and its graphics task, when a race is set up, and at the
// start of a graphics task.
void lambo_viewer_tick(std::uint8_t* rdram);
void lambo_viewer_race_setup();
void lambo_viewer_task_begin(std::uint8_t* rdram);
