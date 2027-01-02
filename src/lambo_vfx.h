#pragma once
// Exhaust flames, wall sparks, soft smoke and lasting tire marks of the "Modern" effects.
// This part is plain simulation and geometry: no guest memory, no clock and no random
// source, so the same input always gives the same picture. docs/modern-effects.md.
#include <array>
#include <cstdint>
#include <vector>

#include "lambo_rain.h"

namespace lambo::vfx {

using Point = lambo::rain::Point; // world units: 100 are one metre
inline constexpr int kPlayers = 4;
inline constexpr int kCars = 24; // by channel, less one: the players, then the computer cars

struct Wheel {
    Point ground;          // where the tire meets the road
    bool grounded = false;
    int surface = 0;       // 0 is asphalt
    float slip = 0;        // 0 to 1
    float spin = 0;        // 0 to 10
};
struct Car {
    bool present = false;
    Point velocity;        // units for each update
    float facing_x = 0, facing_z = 1;
    float speed = 0;       // km/h
    int engine_speed = 0, gear = 0;
    float throttle = 0;    // 0 to 1
    bool dark = false;     // in a tunnel
    std::array<Wheel, 4> wheels{};
};
// A corner of any car that touched a wall in this update.
struct Touch {
    Point at;
    Point velocity;        // of the car
    Point away;            // from the wall, unit length
    float strength = 0;    // speed of the contact, units for each update
    int car = 0;           // its channel
};

struct Puff { Point at, velocity; float radius = 0, growth = 0, opacity = 0; int age = 0, life = 0; std::uint32_t color = 0; };
struct Spark { Point at, velocity; float floor = 0; int age = 0, life = 0; };
struct Mark { Point corner[4]; float opacity = 0; }; // the first two corners are the older end
struct Flame { int left = 0; float strength = 0; std::uint32_t seed = 0; };

inline constexpr std::size_t kPuffs = 160, kSparks = 120, kMarks = 2048;
inline constexpr int kFlameUpdates = 5;
inline constexpr int kFlameEngineSpeed = 6500;

struct Counters { std::uint64_t flames = 0, sparks = 0, smoke_puffs = 0, skid_quads = 0; };

class Effects {
public:
    // One update of the race. A paused race makes no updates.
    void step(const std::array<Car, kCars>& cars, const std::vector<Touch>& touches, bool wet);
    void reset(); // the race ended, or starts again

    const std::vector<Puff>& puffs() const { return puffs_; }
    const std::vector<Spark>& sparks() const { return sparks_; }
    const std::vector<Mark>& marks() const { return marks_; }
    // The newest mark is the one before this place in the ring.
    std::size_t next_mark() const { return next_mark_; }
    const Flame& flame(int car) const { return flames_[std::size_t(car)]; }
    const Counters& counters() const { return counters_; } // of the whole session

private:
    float random(); // 0 to 1
    void burn(int number, const Car& car);
    void smoke(const Car& car, int wheel, bool wet);
    void mark(int number, const Car& car, int wheel, bool wet);
    void spark(const Touch& touch);

    struct Trail { bool open = false; Point at, left, right; };
    std::vector<Puff> puffs_; // oldest first
    std::vector<Spark> sparks_;
    std::vector<Mark> marks_;
    std::size_t next_mark_ = 0;
    std::array<Flame, kCars> flames_{};
    std::array<Car, kCars> last_{};
    std::array<std::array<Trail, 4>, kCars> trails_{};
    std::uint32_t seed_ = 1;
    Counters counters_;
};

// Whether both report one corner. Each step of the physics reports it again.
bool same_corner(const Touch& a, const Touch& b);

// How hard a tire works against the road, 0 to 1. Below the first visible amount it is 0.
float tire_stress(const Wheel& wheel);

struct Vertex { Point at; std::uint32_t rgba = 0; };
// Shapes have few enough vertices for one load of RT64's extended slots.
struct Shape { std::uint32_t first = 0, count = 0, first_index = 0, index_count = 0, opacity = 255; };
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint8_t> indices; // triangles, relative to the shape's first vertex
    std::vector<Shape> shapes;
    void clear() { vertices.clear(); indices.clear(); shapes.clear(); }
};
inline constexpr std::uint32_t kShapeVertices = 13;

struct Limits { std::size_t puffs, sparks, marks; };
constexpr Limits limits(int players) {
    const std::size_t share = players <= 1 ? 1 : players == 2 ? 2 : 4;
    return {kPuffs / share, kSparks / share, 384 / share};
}
struct View { Point eye; float forward_x = 0, forward_z = 1; float light = 1; float ahead = 0; }; // ahead: share of an update

// Each call replaces the mesh. Nothing behind the viewer or too far away is included.
void puff_mesh(const Effects& effects, const View& view, std::size_t limit, Mesh& mesh); // far to near
void spark_mesh(const Effects& effects, const View& view, std::size_t limit, Mesh& mesh);
void mark_mesh(const Effects& effects, const View& view, std::size_t limit, Mesh& mesh);
// In the space of the car, which looks along +Z. Empty when nothing burns.
inline constexpr std::size_t kFlameShapes = 2 * 5;
struct Exhaust { float x = 30, y = 35, z = -206; }; // one of two; the other is at -x
void flame_mesh(const Flame& flame, const Exhaust& exhaust, Mesh& mesh);

} // namespace lambo::vfx

// Guest memory side; game thread only. lambo_vfx_runtime.cpp.
extern "C" {
void lambo_vfx_frame(std::uint8_t* rdram); // a new graphics task; clears the effects outside a race
void lambo_vfx_view(std::uint8_t* rdram);  // after the 3D scene of each view
void lambo_vfx_restart(void);              // the race starts again, or a saved state was loaded
}
