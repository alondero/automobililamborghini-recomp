#include "lambo_pose.h"

#include <cmath>
#include <cstddef>
#include <cstring>

#include "lambo_race_field.h"
#include "lambo_vehicle.h"
#include "recomp.h"

namespace lambo::pose {
namespace {

// Fragile bridge: fields of Vehicle, Racer and Part in guest/race_records.h, by offset.
// - Layout and width: a Real is a float32 and a Whole a signed halfword, except Speed, a
//   word. Parts are 0x40 bytes at 0x80918000, linked by next_part; the first four of a car
//   are its wheels and the fifth its brake lamp.
// - Byte order: guest big-endian; only MEM_H, MEM_W and MEM_B touch it.
// - Owner and time: the game thread owns the records. They are written only while it builds
//   a frame: a ghost's own record, or the field's while the race stands still, and then
//   lambo_replay_viewer.cpp puts every byte back.
// - Failure: object, channel and part numbers are checked; a wrong one changes nothing.
// - Evidence: tests/test_ghost_replay.cpp and docs/race-core-source.md.
// - Replacement: a guest function that fills a declared record.
constexpr std::uint32_t kParts = 0x80918000u, kPartSize = 0x40;
constexpr int kPartCount = 128, kWheelCount = 4, kNone = -1;
constexpr std::uint32_t kFreePart = 0x800A672Eu;        // free_part of guest/object_lists.h
constexpr std::uint32_t kLampMeshes = 0x8013D6D0u;      // a word by category
enum PartField : std::uint32_t { kObject = 0, kNext = 2, kListPrevious = 6, kMesh = 8, kFlags = 12, kAngles = 0x14, kOffsetX = 0x1A, kHeight = 0x1C, kOffsetZ = 0x1E, kColor = 0x20 };
constexpr std::uint16_t kCarFlag = 8;
constexpr std::uint32_t kLinked = 0x5A, kReflectionAt = 0xC0;
constexpr std::uint32_t kSectorAt = 0x24, kTunnelAt = 0x28, kProgressAt = 0x20;
constexpr int kLampFlags = 0x0B;                        // PART_PUSH, PART_POP and PART_MOVE, as the game gives a lamp

constexpr std::array<std::uint32_t, kReals> kRealAt = {0x14, 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x5C, 0x60,
    0x38, 0x3C, 0x40, 0x44, 0x48, 0x4C, 0xBC, 0};
constexpr std::array<std::uint32_t, Sector> kWholeAt = {0x50, 0x52, 0x54, 0x10, 0xB6, 0, 0, 0x92,
    offsetof(LamboVehicleRecord, engine_speed), offsetof(LamboVehicleRecord, gear_state), offsetof(LamboVehicleRecord, throttle_demand)};
static_assert(kRealAt[X] == offsetof(LamboVehicleRecord, position) && kRealAt[FacingX] == offsetof(LamboVehicleRecord, facing_x));
static_assert(kWholeAt[Light] == offsetof(LamboVehicleRecord, light) && kWholeAt[Speed] == offsetof(LamboVehicleRecord, speed) + 2);

int spare_part = kNone;

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
void set_half(std::uint8_t* rdram, std::uint32_t address, int value) { MEM_H(0, at(address)) = static_cast<std::int16_t>(value); }
float real(std::uint8_t* rdram, std::uint32_t address) {
    const std::int32_t bits = MEM_W(0, at(address));
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}
void set_real(std::uint8_t* rdram, std::uint32_t address, float value) {
    std::int32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    MEM_W(0, at(address)) = bits;
}
std::uint32_t record_of(int object) { return LAMBO_VEHICLE_BASE + std::uint32_t(object) * std::uint32_t(sizeof(LamboVehicleRecord)); }
std::uint32_t racer_of(int channel) { return LAMBO_FIELD_AI + std::uint32_t(channel) * std::uint32_t(sizeof(LamboRacerRecord)); }
std::uint32_t part_at(int part) { return kParts + std::uint32_t(part) * kPartSize; }
bool is_object(int object) { return object >= 0 && object < LAMBO_VEHICLE_CAPACITY; }
bool is_part(int part) { return part >= 0 && part < kPartCount; }
bool is_racer(int channel) { return channel >= 1 && channel < LAMBO_RACER_COUNT; }

void show_lamp(std::uint8_t* rdram, int object, int last_wheel, int opacity) {
    const int lamp = half(rdram, part_at(last_wheel) + kNext);
    if (opacity <= 0) {
        set_half(rdram, part_at(last_wheel) + kNext, kNone);
        return;
    }
    int part = lamp;
    if (!is_part(part)) {
        part = spare_part;
        if (!is_part(part)) return;
        spare_part = half(rdram, part_at(part) + kListPrevious);
        const int category = half(rdram, record_of(object) + offsetof(LamboVehicleRecord, category));
        set_half(rdram, part_at(part) + kObject, object);
        set_half(rdram, part_at(part) + kNext, kNone);
        MEM_W(kMesh, at(part_at(part))) = MEM_W(0, at(kLampMeshes + std::uint32_t(category) * 4));
        set_half(rdram, part_at(part) + kFlags, kLampFlags);
        for (std::uint32_t offset = kAngles; offset < kOffsetZ; offset += 2) set_half(rdram, part_at(part) + offset, 0);
        set_half(rdram, part_at(part) + kOffsetZ, -1);
        for (int i = 0; i < 3; ++i) MEM_B(kColor + i, at(part_at(part))) = 0;
        set_half(rdram, part_at(last_wheel) + kNext, part);
    }
    MEM_B(kColor + 3, at(part_at(part))) = static_cast<std::int8_t>(opacity);
}

// Runs over the four wheels of a car and returns the last one, or -1 for a broken list.
template<class Visit> int wheels(std::uint8_t* rdram, int object, Visit visit) {
    int part = half(rdram, record_of(object) + 2);
    for (int wheel = 0;; ++wheel) {
        if (!is_part(part)) return kNone;
        visit(wheel, part_at(part));
        if (wheel == kWheelCount - 1) return part;
        part = half(rdram, part_at(part) + kNext);
    }
}
constexpr std::array<std::uint32_t, kWheelValues> kWheelAt{kAngles, kAngles + 2, kAngles + 4, kHeight};

float turn_between(float from, float to, float share) { return from + std::remainder(to - from, 360.0f) * share; }

} // namespace

bool finite(const Pose& pose) {
    for (const float value : pose.real) if (!std::isfinite(value)) return false;
    return true;
}

Pose between(const Pose& from, const Pose& to, float share) {
    constexpr float kJump = 1500; // 15 m in one update is no driving: 1600 km/h
    if (!(share > 0) || std::hypot(to.real[X] - from.real[X], to.real[Y] - from.real[Y], to.real[Z] - from.real[Z]) > kJump) return from;
    if (share >= 1) return to;
    Pose out = from;
    for (std::size_t i = 0; i < kReals; ++i) out.real[i] = from.real[i] + (to.real[i] - from.real[i]) * share;
    if (std::abs(to.real[Progress] - from.real[Progress]) > 50) out.real[Progress] = from.real[Progress];
    const auto unit = [&](Real first, int count) {
        float length = 0;
        for (int i = 0; i < count; ++i) length += out.real[std::size_t(first + i)] * out.real[std::size_t(first + i)];
        length = std::sqrt(length);
        for (int i = 0; i < count; ++i) out.real[std::size_t(first + i)] = length > 0.01f ? out.real[std::size_t(first + i)] / length : from.real[std::size_t(first + i)];
    };
    unit(NormalX, 3);
    unit(TiltX, 3);
    for (const Real pair : {TiltSin, PitchSin, FacingX, RollSin}) unit(pair, 2);
    const auto blend = [&](int i) { out.whole[std::size_t(i)] = std::int16_t(std::lround(float(from.whole[std::size_t(i)]) + float(to.whole[std::size_t(i)] - from.whole[std::size_t(i)]) * share)); };
    for (const int i : {int(Speed), int(EngineSpeed), int(Throttle), int(Lamp)}) blend(i);
    for (int wheel = 0; wheel < kWheelCount; ++wheel) {
        const int first = Wheels + wheel * kWheelValues;
        for (int i = first; i < first + 3; ++i)
            out.whole[std::size_t(i)] = std::int16_t(std::lround(turn_between(from.whole[std::size_t(i)], to.whole[std::size_t(i)], share)));
        blend(first + 3);
    }
    return out;
}

void begin_frame(std::uint8_t* rdram) { spare_part = half(rdram, kFreePart); }

void set_wheels(std::uint8_t* rdram, int object, std::uint32_t mesh) {
    if (is_object(object)) wheels(rdram, object, [&](int, std::uint32_t part) { MEM_W(kMesh, at(part)) = static_cast<std::int32_t>(mesh); });
}

bool read(std::uint8_t* rdram, int object, int channel, Pose& pose) {
    if (!is_object(object) || !(half(rdram, record_of(object)) & kCarFlag)) return false;
    const std::uint32_t record = record_of(object);
    for (std::size_t i = 0; i < Progress; ++i) pose.real[i] = real(rdram, record + kRealAt[i]);
    for (std::size_t i = 0; i < Sector; ++i) if (kWholeAt[i]) pose.whole[i] = std::int16_t(half(rdram, record + kWholeAt[i]));
    const int reflection = half(rdram, record + kLinked);
    for (int i = 0; i < 2; ++i) pose.whole[std::size_t(ReflectionU + i)] = is_object(reflection) ? std::int16_t(half(rdram, record_of(reflection) + kReflectionAt + std::uint32_t(i) * 2)) : std::int16_t(0);
    pose.real[Progress] = 0;
    pose.whole[Sector] = pose.whole[InTunnel] = 0;
    if (is_racer(channel)) {
        pose.real[Progress] = std::fmod(real(rdram, racer_of(channel) + kProgressAt), 100.0f);
        pose.whole[Sector] = std::int16_t(half(rdram, racer_of(channel) + kSectorAt));
        pose.whole[InTunnel] = std::int16_t(half(rdram, racer_of(channel) + kTunnelAt));
    }
    const int last = wheels(rdram, object, [&](int wheel, std::uint32_t part) {
        for (int i = 0; i < kWheelValues; ++i) pose.whole[std::size_t(Wheels + wheel * kWheelValues + i)] = std::int16_t(half(rdram, part + kWheelAt[std::size_t(i)]));
    });
    if (last == kNone) return false;
    const int lamp = half(rdram, part_at(last) + kNext);
    pose.whole[Lamp] = is_part(lamp) ? std::int16_t(MEM_BU(kColor + 3, at(part_at(lamp)))) : std::int16_t(0);
    return true;
}

void write(std::uint8_t* rdram, int object, int channel, const Pose& pose) {
    if (!is_object(object) || !(half(rdram, record_of(object)) & kCarFlag)) return;
    const std::uint32_t record = record_of(object);
    for (std::size_t i = 0; i < Progress; ++i) set_real(rdram, record + kRealAt[i], pose.real[i]);
    for (std::size_t i = 0; i < Sector; ++i) if (kWholeAt[i] && i != Speed) set_half(rdram, record + kWholeAt[i], pose.whole[i]);
    // A ghost's file can hold any number, and the game looks this one up in a table.
    set_half(rdram, record + kWholeAt[Light], pose.whole[Light] & 3);
    MEM_W(offsetof(LamboVehicleRecord, speed), at(record)) = pose.whole[Speed];
    const int reflection = half(rdram, record + kLinked);
    if (is_object(reflection))
        for (int i = 0; i < 2; ++i) set_half(rdram, record_of(reflection) + kReflectionAt + std::uint32_t(i) * 2, pose.whole[std::size_t(ReflectionU + i)]);
    if (is_racer(channel)) {
        set_half(rdram, racer_of(channel) + kSectorAt, pose.whole[Sector]);
        set_half(rdram, racer_of(channel) + kSectorAt + 2, pose.whole[Sector]); // last_sector
        set_half(rdram, racer_of(channel) + kTunnelAt, pose.whole[InTunnel]);
    }
    const int last = wheels(rdram, object, [&](int wheel, std::uint32_t part) {
        for (int i = 0; i < kWheelValues; ++i) set_half(rdram, part + kWheelAt[std::size_t(i)], pose.whole[std::size_t(Wheels + wheel * kWheelValues + i)]);
    });
    if (last != kNone) show_lamp(rdram, object, last, pose.whole[Lamp]);
}

} // namespace lambo::pose
