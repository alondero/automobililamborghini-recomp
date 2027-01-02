#include "lambo_race_snapshot.h"

#include "lambo_course.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>

#include "lambo_race_field.h"
#include "lambo_track.h"
#include "lambo_vehicle.h"
#include "recomp.h"

namespace lambo::race {
namespace {

// Fragile bridge: the race's fixed USA globals and tables, as guest/guest_globals.h,
// guest/race_world.h and guest/hud_dispatch.h name them.
// - Layout and width: halfwords unless read by word() or real(). A RaceTime is four
//   halfwords: hours, minutes, seconds and ticks of 1/60 second. A Waypoint is 16 bytes:
//   float32 x and z in metres, then width and event. A Route is eight halfwords: first,
//   last, previous, next, pit_forward, pit_reverse, start_percent, length_percent.
// - Byte order: guest big-endian; read only through MEM_H, MEM_W and MEM_B, which undo
//   the word swizzle of RDRAM.
// - Owner and timing: the game thread writes them. They are read there, before the
//   update that changes them, and leave as copies.
// - Failure: indexes and addresses from the guest are bounded before use, so a wrong one
//   gives an empty display. Nothing is written.
// - Replacement: a guest-side publisher that fills a declared record.
constexpr std::uint32_t kPlayerCount = 0x800CE6A4, kPhase = 0x800CE6B0, kArcadeTime = 0x800CE76E, kLapCount = 0x800CE78C;
constexpr std::uint32_t kCircuit = 0x800CE794, kReversed = 0x800CE7A8, kPitStops = 0x800CE7B0, kSplitLayout = 0x800CE7BC;
constexpr std::uint32_t kStartTicks = 0x800CE7C4, kShowMph = 0x800CE802, kPauseMenu = 0x800CE808, kPauseCursor = 0x800CE810;
constexpr std::size_t kReplayEntry = 5, kPhotoEntry = 7; // the game has seven entries, and the photo mode comes with the replay
constexpr std::uint32_t kPauseEntries = 0x801797D0, kFadeLevel = 0x800A2D08, kRetraces = 0x8008C188;
constexpr std::uint32_t kNotice = 0x800986AE, kTurnSign = 0x800986CE, kTurnSignTicks = 0x800986DE;
constexpr std::uint32_t kPitSign = 0x800986EE, kPitSignTicks = 0x800986FE, kNoticeBlocked = 0x800987E8;
constexpr std::uint32_t kLapClock = 0x80098768, kLastLap = 0x800987A8, kOwnBest = 0x800987F8, kPitClocks = 0x80098850;
constexpr std::uint32_t kRaceTimes = 0x80098CB0, kRecord = 0x80098838;
constexpr std::uint32_t kNames = 0x800A4819, kNameRoom = 13;
constexpr std::uint32_t kEngines = 0x8013E0F0, kEngineSize = 0x34, kCategories = 24;
constexpr std::uint32_t kFrontTire = 0x8013E290, kRearTire = 0x8013E2D0, kTireFloor = 0x8008930C;
// guest/pit_state.h; two players at most, from 0.
constexpr std::uint32_t kPitStages = 0x8020FBC0, kPitStageIndex = 0x8020FBC8, kPitPressure = 0x8020FC9C;
constexpr std::uint32_t kPitLimit = 0x80229CA8, kPitSpill = 0x80229CB0, kPitFuel = 0x8020FCA4, kPitTurns = 0x8020FBA0, kPitFitted = 0x8020FB38;
constexpr float kPitScale = 46, kPitTank = 46 * 64, kPitTurnsWanted = 16;
constexpr std::uint32_t kWaypoints = 0x800BF1C8, kRoutes = 0x80121750, kWaypointSize = 0x10, kRouteSize = 0x10;
constexpr int kRaceState = 8, kFinishEvent = 1, kMaximumRoutes = 64, kMaximumPoints = 4096;
constexpr int kNoTimeMinutes = 60; // the game's own mark for a missing time
constexpr float kMetre = 0.01f;    // positions are in centimetres

struct Guest {
    std::uint8_t* rdram;
    static gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
    int byte(std::uint32_t address) const { return MEM_B(0, at(address)); }
    int half(std::uint32_t address) const { return MEM_H(0, at(address)); }
    std::uint32_t word(std::uint32_t address) const { return static_cast<std::uint32_t>(MEM_W(0, at(address))); }
    float real(std::uint32_t address) const {
        const std::uint32_t bits = word(address);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return std::isfinite(value) ? value : 0.0f;
    }
    int time(std::uint32_t address) const {
        const int minutes = half(address + 2), seconds = half(address + 4), ticks = half(address + 6);
        if (minutes < 0 || seconds < 0 || ticks < 0 || minutes >= kNoTimeMinutes) return kNoTime;
        return (minutes * 60 + seconds) * kTicksPerSecond + ticks;
    }
};

bool in_memory(std::uint32_t address, std::uint32_t size) {
    return address % 4 == 0 && address >= 0x80000000u && address < LAMBO_FIELD_BASE + LAMBO_FIELD_SIZE && size <= LAMBO_FIELD_BASE + LAMBO_FIELD_SIZE - address;
}

void read_car(const Guest& guest, int channel, Car& car) {
    using Record = LamboVehicleRecord;
    const int body = guest.half(LAMBO_FIELD_BODIES + std::uint32_t(channel) * 2);
    if (body < 0 || body >= LAMBO_VEHICLE_CAPACITY || guest.half(LAMBO_RACER_FIELD(channel, active)) != 1) return;
    const std::uint32_t vehicle = LAMBO_VEHICLE_BASE + std::uint32_t(body) * std::uint32_t(sizeof(Record));
    car.present = true;
    car.channel = guest.half(vehicle + offsetof(Record, channel));
    car.rank = guest.half(LAMBO_RACER_FIELD(channel, rank));
    car.place = guest.half(LAMBO_RACER_FIELD(channel, place));
    car.lap = guest.half(LAMBO_RACER_FIELD(channel, lap));
    car.status = guest.half(LAMBO_RACER_FIELD(channel, status));
    car.category = guest.half(vehicle + offsetof(Record, category));
    car.speed = static_cast<int>(guest.word(vehicle + offsetof(Record, speed)));
    car.progress = guest.real(LAMBO_RACER_FIELD(channel, progress));
    car.x = guest.real(vehicle + offsetof(Record, position)) * kMetre;
    car.z = guest.real(vehicle + offsetof(Record, position) + 8) * kMetre;
    car.forward_x = guest.real(vehicle + offsetof(Record, facing_x));
    car.forward_z = guest.real(vehicle + offsetof(Record, facing_z));
    car.in_tunnel = guest.half(LAMBO_RACER_FIELD(channel, in_tunnel)) != 0;
    car.in_pit = guest.half(LAMBO_RACER_FIELD(channel, pit_view)) != 0;
}

void read_player(const Guest& guest, int channel, int difficulty, Player& player) {
    using Record = LamboVehicleRecord;
    [[maybe_unused]] std::uint8_t* rdram = guest.rdram; // for MEM_B
    const int body = guest.half(LAMBO_FIELD_BODIES + std::uint32_t(channel) * 2);
    if (body < 0 || body >= LAMBO_VEHICLE_CAPACITY || guest.half(LAMBO_RACER_FIELD(channel, active)) != 1) return;
    const std::uint32_t vehicle = LAMBO_VEHICLE_BASE + std::uint32_t(body) * std::uint32_t(sizeof(Record));
    const std::uint32_t category = std::uint32_t(guest.half(vehicle + offsetof(Record, category)));
    const std::uint32_t index = std::uint32_t(channel - 1);
    player.car = channel - 1;
    for (std::uint32_t i = 0; i < kNameRoom; ++i) {
        const char letter = static_cast<char>(MEM_B(0, Guest::at(kNames + std::uint32_t(channel) * kNameRoom + i)));
        if (!((letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') || letter == ' ')) break;
        player.name += letter;
    }
    player.name.erase(player.name.find_last_not_of(' ') + 1);
    player.engine_speed = guest.half(vehicle + offsetof(Record, engine_speed));
    player.gear = guest.half(vehicle + offsetof(Record, gear_state));
    player.throttle = std::clamp(guest.half(vehicle + offsetof(Record, throttle_demand)) / 100.0f, 0.0f, 1.0f);
    const bool braking = guest.half(vehicle + offsetof(Record, brake_latch)) & 0x7fff;
    player.brake = braking ? std::clamp(guest.real(vehicle + offsetof(Record, brake_demand)) / 16.0f, 0.0f, 1.0f) : 0.0f;
    if (category < kCategories) {
        player.shift_speed = guest.half(kEngines + category * kEngineSize + 2);
        for (std::uint32_t wheel = 0; wheel < 4; ++wheel) {
            const float fresh = guest.real((wheel < 2 ? kFrontTire : kRearTire) + category * 8 + std::uint32_t(difficulty) * 4);
            const float grip = guest.real(vehicle + offsetof(Record, physics_scratch) + wheel * 4);
            const float floor = std::clamp(guest.real(kTireFloor + std::uint32_t(difficulty) * 4), 0.0f, 0.99f);
            player.tire[wheel] = fresh > 0 ? std::clamp((grip / fresh - floor) / (1.0f - floor), 0.0f, 1.0f) : 1.0f;
        }
    }
    if (index < 2 && guest.half(LAMBO_RACER_FIELD(channel, pit_view)) != 0) {
        Pit& pit = player.pit;
        const int step = guest.byte(kPitStageIndex + index);
        if (step >= 0 && step < 8) pit.stage = std::clamp(guest.byte(kPitStages + std::uint32_t(step)), 0, int(Pit::Exit));
        const auto share = [&](std::uint32_t address, float full) {
            return std::clamp(float(std::int32_t(guest.word(address + index * 4))) / full, 0.0f, 1.0f);
        };
        pit.pressure = share(kPitPressure, kPitScale);
        pit.limit = share(kPitLimit, kPitScale);
        pit.tank = share(kPitFuel, kPitTank);
        pit.turns = share(kPitTurns, kPitTurnsWanted);
        pit.spilling = guest.half(kPitSpill + index * 2) != 0;
        for (std::uint32_t tire = 0; tire < 4; ++tire) pit.fitted[tire] = guest.byte(kPitFitted + index * 4 + tire) != 0;
    }
    player.fuel = std::clamp(guest.real(LAMBO_RACER_FIELD(channel, fuel)), 0.0f, 100.0f);
    const std::uint32_t slot = std::uint32_t(channel) * 2;
    const int notice = guest.half(kNotice + slot);
    player.notice = notice > 0 && notice < kNotices ? notice : 0;
    const auto sign = [&](std::uint32_t ticks, std::uint32_t picture, int pictures) {
        const int number = guest.half(picture + slot);
        return guest.half(ticks + slot) != 0 && number >= 0 && number < pictures ? number + 1 : 0;
    };
    player.turn_sign = sign(kTurnSignTicks, kTurnSign, kTurnSigns);
    player.pit_sign = sign(kPitSignTicks, kPitSign, kPitSigns);
    player.lap_shown = guest.half(kNoticeBlocked + index * 2) != 0;
    player.lap_ticks = guest.time(kLapClock + index * 8);
    player.last_ticks = guest.time(kLastLap + index * 8);
    player.best_ticks = guest.time(kOwnBest + index * 8);
    player.race_ticks = guest.time(kRaceTimes + index * 8);
    player.pit_ticks = guest.time(kPitClocks + index * 8);
}

struct Store {
    std::mutex mutex;
    Snapshot snapshot;
    // Game thread only.
    double clock = 0;
    int races = 0;
    std::uint64_t updates = 0;
    std::uint64_t course_key = 0;
    std::shared_ptr<const Course> course;
    bool racing = false;
};
Store store;

// Changes when a race, a save state or an import puts another course in memory.
std::uint64_t course_key(const Guest& guest) {
    const std::uint32_t points = guest.word(kWaypoints);
    std::uint64_t key = 1469598103934665603ull;
    const auto mix = [&](std::uint32_t value) { key = (key ^ value) * 1099511628211ull; };
    mix(points);
    mix(guest.word(LAMBO_GUEST_TRACK_HEADER_ADDR));
    if (in_memory(points, 8 * kWaypointSize))
        for (std::uint32_t i = 0; i < 8 * kWaypointSize; i += 4) mix(guest.word(points + i));
    return key;
}

} // namespace

std::shared_ptr<Course> read_course(std::uint8_t* rdram) {
    const Guest guest{rdram};
    const std::uint32_t points = guest.word(kWaypoints);
    const auto field = [&](int route, int index) { return guest.half(kRoutes + std::uint32_t(route) * kRouteSize + std::uint32_t(index) * 2); };
    const auto point = [&](int index) {
        const std::uint32_t at = points + std::uint32_t(index) * kWaypointSize;
        return CoursePoint{guest.real(at), guest.real(at + 4)};
    };
    const auto run = [&](int route) {
        const int first = field(route, 0), last = field(route, 1);
        return first >= 0 && last >= first && last < kMaximumPoints &&
               in_memory(points + std::uint32_t(first) * kWaypointSize, std::uint32_t(last - first + 1) * kWaypointSize);
    };
    auto course = std::make_shared<Course>();
    const std::uint32_t header = guest.word(LAMBO_GUEST_TRACK_HEADER_ADDR);
    if (!in_memory(header, sizeof(LamboTrackHeader))) return nullptr;
    const std::int32_t start = std::int32_t(guest.word(header + offsetof(LamboTrackHeader, starts) + offsetof(LamboStartRecord, route)));
    std::vector<int> visited;
    int finish = -1;
    for (int route = start; route >= 0 && route < kMaximumRoutes && std::find(visited.begin(), visited.end(), route) == visited.end();
         route = field(route, 3)) {
        if (!run(route)) return nullptr;
        visited.push_back(route);
        for (int i = field(route, 0); i <= field(route, 1); ++i) {
            if (guest.half(points + std::uint32_t(i) * kWaypointSize + 10) == kFinishEvent) finish = int(course->line.size());
            course->line.push_back(point(i));
        }
        const int pit = field(route, 4);
        if (pit >= 0 && pit < kMaximumRoutes && run(pit)) {
            auto& lane = course->pits.emplace_back();
            for (int i = field(pit, 0); i <= field(pit, 1); ++i) lane.push_back(point(i));
        }
    }
    const int count = int(course->line.size());
    if (count < 3) return nullptr;
    course->low = course->high = course->line[0];
    for (const CoursePoint& p : course->line) {
        course->low = {std::min(course->low.x, p.x), std::min(course->low.z, p.z)};
        course->high = {std::max(course->high.x, p.x), std::max(course->high.z, p.z)};
    }
    if (finish < 0) finish = 0;
    course->finish = course->line[std::size_t(finish)];
    const CoursePoint before = course->line[std::size_t((finish + count - 1) % count)], after = course->line[std::size_t((finish + 1) % count)];
    const float x = after.x - before.x, z = after.z - before.z, length = std::hypot(x, z);
    course->finish_along = length > 0 ? CoursePoint{x / length, z / length} : CoursePoint{0, 1};
    return course;
}

Snapshot read_snapshot(std::uint8_t* rdram) {
    const Guest guest{rdram};
    Snapshot out;
    out.mode = guest.half(LAMBO_GUEST_RACE_MODE_ADDR);
    out.players = guest.half(kPlayerCount);
    out.field = guest.half(LAMBO_GUEST_FIELD_COUNT_ADDR);
    out.valid = guest.half(LAMBO_GUEST_GAME_STATE_ADDR) == kRaceState && out.mode != Demo && out.players >= 1 &&
                out.players <= kPlayers && out.field >= out.players && out.field <= kCars;
    if (!out.valid) return out;
    out.phase = guest.half(kPhase);
    out.laps = guest.half(kLapCount);
    out.circuit = guest.half(kCircuit);
    out.reversed = guest.half(kReversed) != 0;
    out.mirrored = lambo::course::mirrored.load(std::memory_order_relaxed);
    out.side_by_side = out.players == 2 && guest.half(kSplitLayout) != 0;
    out.pit_stops = guest.half(kPitStops) != 0;
    out.mph = guest.half(kShowMph) != 0;
    out.arcade_seconds = guest.half(kArcadeTime);
    out.record_ticks = guest.time(kRecord);
    out.start_ticks = guest.half(kStartTicks);
    out.brightness = std::clamp(guest.half(kFadeLevel) / 255.0f, 0.0f, 1.0f);
    out.pause.open = guest.half(kPauseMenu) == 1;
    out.viewing = guest.half(kPauseMenu) == 2 || guest.half(kPauseMenu) == 4; // also the replay
    out.pause.cursor = std::clamp(guest.half(kPauseCursor), 0, int(out.pause.entry.size()) - 1);
    for (std::size_t i = 0; i < kPhotoEntry; ++i) out.pause.entry[i] = guest.half(kPauseEntries + std::uint32_t(i) * 2) != 0;
    out.pause.entry[kPhotoEntry] = out.pause.entry[kReplayEntry];
    for (int channel = 1; channel <= out.field; ++channel) {
        read_car(guest, channel, out.cars[std::size_t(channel - 1)]);
        out.cars_present += out.cars[std::size_t(channel - 1)].present;
    }
    const int difficulty = std::clamp(guest.half(LAMBO_GUEST_RACE_DIFFICULTY_ADDR), 0, 1);
    for (int channel = 1; channel <= out.players; ++channel) read_player(guest, channel, difficulty, out.player[std::size_t(channel - 1)]);
    return out;
}

void publish(std::uint8_t* rdram) {
    const Guest guest{rdram};
    Snapshot next = read_snapshot(rdram);
    if (next.valid) {
        if (!store.racing) {
            store.racing = true;
            store.clock = 0;
            ++store.races;
            store.course_key = 0;
        }
        if (next.phase == Racing && guest.half(kPauseMenu) == 0) store.clock += std::clamp(guest.half(kRetraces), 0, 10) / 60.0;
        const std::uint64_t key = course_key(guest);
        if (key != store.course_key) {
            store.course_key = key;
            auto course = read_course(rdram);
            if (course) course->revision = std::uint32_t(key ^ key >> 32) | 1u;
            store.course = std::move(course);
        }
        next.course = store.course;
        next.imported_course = false;
    } else {
        store.racing = false;
    }
    next.clock = store.clock;
    next.race = store.races;
    next.update = ++store.updates;
    std::lock_guard lock(store.mutex);
    if (next.valid) next.ghost = std::move(store.snapshot.ghost);
    store.snapshot = std::move(next);
}

void show_ghost(const GhostCar& ghost) {
    std::lock_guard lock(store.mutex);
    store.snapshot.ghost = ghost;
}

Snapshot latest() {
    std::lock_guard lock(store.mutex);
    return store.snapshot;
}

} // namespace lambo::race
