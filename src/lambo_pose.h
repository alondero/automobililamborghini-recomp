#pragma once
// Everything that makes one car look as it does in one update: what the scene builder and
// the cameras read of a vehicle record. Ghosts and the replay keep these and put them
// back. docs/ghosts-and-replay.md
#include <array>
#include <cstdint>

namespace lambo::pose {

// Single precision, as the game keeps them. A sine is always followed by its cosine.
enum Real {
    X, Y, Z,                    // centimetres
    NormalX, NormalY, NormalZ,  // of the ground; x has its sign turned
    TiltX, TiltY, TiltZ, TiltSin, TiltCos,
    PitchSin, PitchCos, FacingX, FacingZ, RollSin, RollCos,
    LightScale,
    Progress,                   // percent of the lap
    kReals
};
enum Whole {
    RotationY, RotationX, RotationZ, // 64ths of a degree
    Turns, Light,
    ReflectionU, ReflectionV,   // 0 to 255
    Speed,                      // km/h
    EngineSpeed, Gear, Throttle,
    Sector,                     // of the track, under the car
    InTunnel,
    Lamp,                       // opacity of the brake lamp, 0 when it is off
    Wheels,                     // from here for each of four: tilt, steer and roll in degrees, and height
    kWheelValues = 4,
    kWholes = Wheels + 4 * kWheelValues
};

struct Pose {
    std::array<float, kReals> real{};
    std::array<std::int16_t, kWholes> whole{};
    bool operator==(const Pose&) const = default;
};

bool finite(const Pose& pose);
// Between two updates, `share` from 0 to 1. 0 gives `from` itself, bit for bit. A car that
// was put somewhere else in between stays where it was.
Pose between(const Pose& from, const Pose& to, float share);

// Game thread. `object` is a place in the vehicle table and `channel` the racer's, or 0
// for a car without one. read() gives false for an object that is no car.
bool read(std::uint8_t* rdram, int object, int channel, Pose& pose);
void write(std::uint8_t* rdram, int object, int channel, const Pose& pose);

// Gives all four wheels of a car this mesh.
void set_wheels(std::uint8_t* rdram, int object, std::uint32_t mesh);

// Lamps that write() had to add take free parts of the game without telling it, so that
// the game's own lists never change. Call before the first write() of a frame.
void begin_frame(std::uint8_t* rdram);

} // namespace lambo::pose
