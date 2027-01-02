// Records the laps of a time trial and drives the ghost: what guest/ghost_car.c asks for,
// and one sample of the player's car after each update. docs/ghosts-and-replay.md
#include "lambo_ghost.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <unordered_map>
#include <utility>

#include "../guest/ghost_request.h"
#include "lambo_car_card.h"
#include "lambo_cheats.h"
#include "lambo_config.h"
#include "lambo_file_writer.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_native_ticks.h"
#include "lambo_race_field.h"
#include "lambo_race_snapshot.h"
#include "lambo_vehicle.h"
#include "lambo_replay_viewer.h"
#include "recomp.h"

namespace lambo::ghost {
namespace {

// Fragile bridge: the 24 car models of the USA game, as in lambo_paint_shop_runtime.cpp:
// word +4 is a car's pictures, six drawing lists by distance at +0x10 of them, and +8 its
// five parts of 0x20 bytes, with the wheel's mesh at +4. ROM data, read only. The copies
// that can be seen through are in the port's memory behind the paint shop's, which a save
// state does not hold: the stamp at their start tells whether they are still there.
constexpr std::uint32_t kModelTable = 0x8013D490u, kModelSize = 0x18, kTexture = 4, kBody = 8;
constexpr std::uint32_t kDetail = 0x40, kLists = 0x10, kLevels = 6, kParts = 5, kPart = 0x20, kMesh = 4;
constexpr std::uint32_t kGameEnd = 0x80800000u, kArea = 0x80A40000u, kPlace = 0x8000u;
constexpr std::uint32_t kTextureAt = 0x40, kWheelAt = 0x80, kBodyAt = 0xC0, kRestAt = 0x180;
constexpr int kTurns = 2, kLongestList = 512;       // the renderer can still read the last one

// The one drawing mode of a car's body and wheels: solid, in the fog of the track. The
// other blends the finished colour over the picture by the alpha of the fog colour.
constexpr std::uint32_t kSetMode = 0xB900031Du, kSolid = 0xC8112230u, kGlass = 0xC9104A70u;
constexpr std::uint32_t kRunList = 0x06000000u, kEnd = 0xB8;

// Race storage of the port after ghost_object of guest/ghost_car.c, so a save state keeps
// it: the updates of this lap, and a number that only this recording has.
constexpr std::uint32_t kLapUpdates = 0x809015CCu, kRecording = 0x809015D0u;
constexpr int kRaceState = 8, kHuman = 1, kUpdatesPerSecond = 30;
// race_phase, pause_menu and the first of controller_pads in guest/guest_globals.h.
constexpr std::uint32_t kPhase = 0x800CE6B0u, kPauseMenu = 0x800CE808u, kPads = 0x800A39E0u;

constexpr float kFull = 150, kNear = 250, kFar = 1100;  // of 255; centimetres between the cars
constexpr double kFade = 1.0;                           // seconds after its lap

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
std::uint32_t word(std::uint8_t* rdram, std::uint32_t address) { return static_cast<std::uint32_t>(MEM_W(0, at(address))); }
void put(std::uint8_t* rdram, std::uint32_t address, std::uint32_t value) { MEM_W(0, at(address)) = static_cast<std::int32_t>(value); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
bool in_game(std::uint32_t address) { return address >= 0x80000400u && address < kGameEnd && address % 4 == 0; }
std::uint32_t model_word(std::uint8_t* rdram, int model, std::uint32_t offset) { return word(rdram, kModelTable + std::uint32_t(model) * kModelSize + offset); }
int category_of(std::uint8_t* rdram, int model) { return half(rdram, kModelTable + std::uint32_t(model) * kModelSize) & 7; }

// Writes the see-through copy of one car.
class Glass {
public:
    Glass(std::uint8_t* rdram, std::uint32_t place) : rdram(rdram), place_(place), next_(place + kRestAt) {}
    bool build(int model) {
        const std::uint32_t texture = model_word(rdram, model, kTexture), body = model_word(rdram, model, kBody);
        if (!in_game(texture) || !in_game(body)) return false;
        detail(texture, kTextureAt);
        for (std::uint32_t offset = 0; offset < kParts * kPart; offset += 4) put(rdram, place_ + kBodyAt + offset, word(rdram, body + offset));
        const std::uint32_t wheel = word(rdram, body + kMesh); // the same for all four
        if (!in_game(wheel)) return false;
        detail(wheel, kWheelAt);
        for (std::uint32_t part = 0; part < 4; ++part)
            if (word(rdram, body + part * kPart + kMesh) == wheel) put(rdram, place_ + kBodyAt + part * kPart + kMesh, place_ + kWheelAt);
        return !full_ && changed_ > 0;
    }
private:
    void detail(std::uint32_t from, std::uint32_t to) {
        for (std::uint32_t offset = 0; offset < kDetail; offset += 4) put(rdram, place_ + to + offset, word(rdram, from + offset));
        for (std::uint32_t level = 0; level < kLevels; ++level)
            put(rdram, place_ + to + kLists + level * 4, copy(word(rdram, from + kLists + level * 4), 0));
    }
    std::uint32_t copy(std::uint32_t list, int depth) {
        if (!in_game(list)) return list;
        if (const auto known = lists_.find(list); known != lists_.end()) return known->second;
        std::vector<std::array<std::uint32_t, 2>> commands;
        bool other = false;
        for (std::uint32_t from = list;; from += 8) {
            if (!in_game(from) || int(commands.size()) >= kLongestList) return lists_[list] = list;
            commands.push_back({word(rdram, from), word(rdram, from + 4)});
            auto& [first, second] = commands.back();
            if (first >> 24 == kEnd) break;
            if (first == kSetMode && second == kSolid) { second = kGlass; other = true; ++changed_; }
            if (first == kRunList && depth < 2)
                if (const std::uint32_t inner = copy(second, depth + 1); inner != second) { second = inner; other = true; }
        }
        if (!other) return lists_[list] = list;
        const std::uint32_t start = next_;
        next_ += std::uint32_t(commands.size()) * 8;
        if (next_ > place_ + kPlace) { full_ = true; return list; }
        for (std::uint32_t i = 0; i < commands.size(); ++i)
            for (std::uint32_t part = 0; part < 2; ++part) put(rdram, start + i * 8 + part * 4, commands[i][part]);
        return lists_[list] = start;
    }
    std::uint8_t* rdram;
    std::uint32_t place_, next_;
    std::unordered_map<std::uint32_t, std::uint32_t> lists_;
    int changed_ = 0;
    bool full_ = false;
};

struct Place { int model = -1; std::uint32_t stamp = 0; };

// Game thread.
std::array<Place, kTurns> places;
int turn = 0;
std::uint32_t stamps = 0, recordings = 0;
std::optional<Ghost> rival;     // the one on the road
Ghost lap;                      // that is being driven
bool recording = false, before_line = false;
int finished = 0;               // the time of the lap that ended in this update
std::optional<course::Key> finished_on; // nothing when that lap counts on no course
bool may_show = false;          // in this race

FileWriter writer;

std::uint32_t place_at(int number) { return kArea + std::uint32_t(number) * kPlace; }
bool whole(std::uint8_t* rdram, int number) {
    const Place& place = places[std::size_t(number)];
    return place.stamp != 0 && word(rdram, place_at(number)) == place.stamp;
}
// The newest place, with this car in it.
bool ready(std::uint8_t* rdram, int model) {
    if (whole(rdram, turn) && places[std::size_t(turn)].model == model) return true;
    turn = (turn + 1) % kTurns;
    places[std::size_t(turn)] = {};
    if (!Glass(rdram, place_at(turn)).build(model)) {
        LAMBO_LOG_WARN("ghost", "car %d cannot be drawn as a ghost\n", model);
        return false;
    }
    places[std::size_t(turn)] = {model, ++stamps};
    put(rdram, place_at(turn), stamps);
    return true;
}

bool is_trial(std::uint8_t* rdram) {
    return half(rdram, LAMBO_GUEST_RACE_MODE_ADDR) == race::TimeTrial && half(rdram, LAMBO_GUEST_PLAYER_COUNT_ADDR) == 1;
}
int model_of_player(std::uint8_t* rdram) { return std::clamp(half(rdram, LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR), 0, kModels - 1); }
int object_of_player(std::uint8_t* rdram) { return half(rdram, LAMBO_FIELD_BODIES + kHuman * 2); }
int updates(std::uint8_t* rdram) { return int(word(rdram, kLapUpdates)); }

enum Setting { Off, Best, Chosen };
Setting setting() { return Setting(config::choice(config::Choice::TimeTrialGhost)); }

// The ghost that this race asks for.
std::optional<Ghost> wanted(const course::Key& course) {
    finish_saving();
    const auto items = list(folder());
    const Item* item = best(items, course);
    if (setting() == Chosen)
        if (const std::string name = chosen(folder(), course); !name.empty()) {
            const auto found = std::ranges::find_if(items, [&](const Item& each) { return each.header.course == course && each.path.filename().string() == name; });
            if (found != items.end()) item = &*found;
        }
    if (!item) return {};
    std::string problem;
    auto ghost = open_file(item->path, problem);
    if (ghost) LAMBO_LOG_INFO("ghost", "against %s\n", item->path.filename().string().c_str());
    else LAMBO_LOG_WARN("ghost", "%s: %s\n", item->path.filename().string().c_str(), problem.c_str());
    return ghost;
}

void begin(std::uint8_t* rdram) {
    lap.samples.clear();
    recording = true;
    put(rdram, kLapUpdates, 0);
    put(rdram, kRecording, ++recordings);
}

Sample sample(std::uint8_t* rdram) {
    Sample out;
    recording &= pose::read(rdram, object_of_player(rdram), kHuman, out.pose);
    out.buttons = MEM_HU(0, at(kPads));
    out.stick_x = std::int8_t(MEM_B(2, at(kPads)));
    out.stick_y = std::int8_t(MEM_B(3, at(kPads)));
    return out;
}

const char* handling_name() {
    constexpr std::array names{"Original", "Grip", "Loose"};
    return names[std::size_t(config::handling())];
}

void finish(std::uint8_t* rdram, int ticks, const course::Key& course) {
    const race::Snapshot race = race::read_snapshot(rdram);
    lap.header.course = course;
    lap.header.model = model_of_player(rdram);
    const auto* stats = car_card::stats_for_category(category_of(rdram, lap.header.model));
    lap.header.car = stats ? stats->name : "";
    lap.header.driver = race.player[0].name;
    lap.header.ticks = ticks;
    lap.header.updates_per_second = kUpdatesPerSecond;
    lap.header.handling = handling_name();
    LAMBO_LOG_INFO("ghost", "lap ticks=%d updates=%d\n", ticks, int(lap.samples.size()) - 1);
    // A personal best is the ghost of the next lap. One that the player chose stays.
    const bool keeps = setting() == Chosen && rival;
    if (!keeps && (!rival || ticks < rival->header.ticks)) rival = lap;
    writer.start([done = std::move(lap)] {
        std::filesystem::path path;
        if (const std::string problem = store(folder(), done, path); !problem.empty()) LAMBO_LOG_WARN("ghost", "%s\n", problem.c_str());
        else if (!path.empty()) LAMBO_LOG_INFO("ghost", "saved %s\n", path.filename().string().c_str());
    });
    lap = {};
}

// For the picture being built, which may come before its update is over.
double seconds_of_lap(std::uint8_t* rdram) {
    return finished ? 0.0 : std::max(0.0, updates(rdram) - 1.0 + ticks::share()) / kUpdatesPerSecond;
}

// Puts the ghost's object where it is now, in the right car; its opacity, or 0.
int move(std::uint8_t* rdram, int object) {
    if (viewer::watching() || !may_show || !rival || object < 0 || object >= LAMBO_VEHICLE_CAPACITY || word(rdram, kRecording) == 0) return 0;
    const double seconds = seconds_of_lap(rdram), after = seconds - length(*rival);
    if (after >= kFade || !ready(rdram, rival->header.model)) return 0;
    const std::uint32_t record = LAMBO_VEHICLE_BASE + std::uint32_t(object) * std::uint32_t(sizeof(LamboVehicleRecord));
    put(rdram, record + offsetof(LamboVehicleRecord, model), place_at(turn) + kTextureAt);
    MEM_H(offsetof(LamboVehicleRecord, category), at(record)) = std::int16_t(category_of(rdram, rival->header.model));
    pose::set_wheels(rdram, object, place_at(turn) + kWheelAt);
    pose::Pose pose = at(*rival, seconds);
    const auto& place = pose.real;
    const std::uint32_t player = LAMBO_VEHICLE_BASE + std::uint32_t(std::clamp(object_of_player(rdram), 0, LAMBO_VEHICLE_CAPACITY - 1)) * std::uint32_t(sizeof(LamboVehicleRecord));
    std::array<float, 3> own{};
    for (std::uint32_t i = 0; i < 3; ++i) own[i] = std::bit_cast<float>(word(rdram, player + offsetof(LamboVehicleRecord, position) + i * 4));
    const float distance = std::hypot(place[pose::X] - own[0], place[pose::Y] - own[1], place[pose::Z] - own[2]);
    // Through a ghost at the same place the player still has to see the road.
    float share = std::clamp((distance - kNear) / (kFar - kNear), 0.0f, 1.0f);
    share = share * share * (3 - 2 * share) * (after > 0 ? float(1 - after / kFade) : 1.0f);
    const int opacity = int(kFull * share + 0.5f);
    pose.whole[pose::Lamp] = std::int16_t(pose.whole[pose::Lamp] * opacity / 255);
    pose::begin_frame(rdram);
    pose::write(rdram, object, 0, pose);
    return opacity;
}

} // namespace

std::filesystem::path folder() { return config::app_config_dir() / "ghosts"; }
void finish_saving() { writer.finish(); }

} // namespace lambo::ghost

using namespace lambo;
using namespace lambo::ghost;

// One enum ghost_request in a0 and the object of a GHOST_POSE in a1; the answer in v0.
extern "C" void lambo_ghost(std::uint8_t* rdram, recomp_context* ctx) {
    const int request = static_cast<std::int32_t>(ctx->r4);
    const int model = rival ? rival->header.model : model_of_player(rdram);
    int answer = -1;
    switch (request) {
    case GHOST_CATEGORY:
        // Once in each race setup.
        recording = false;
        finished = 0;
        rival.reset();
        put(rdram, kLapUpdates, 0);
        put(rdram, kRecording, 0);
        race::show_ghost({});
        may_show = is_trial(rdram) && setting() != Off;
        if (may_show) rival = wanted(course::now(rdram));
        // Without a lap to beat the first one of this race will be the ghost.
        if (may_show) may_show = ready(rdram, rival ? rival->header.model : model_of_player(rdram));
        if (may_show) answer = category_of(rdram, rival ? rival->header.model : model_of_player(rdram));
        break;
    case GHOST_TEXTURE: if (ready(rdram, model)) answer = std::int32_t(place_at(turn) + kTextureAt); break;
    case GHOST_BODY: if (ready(rdram, model)) answer = std::int32_t(place_at(turn) + kBodyAt); break;
    case GHOST_POSE: answer = move(rdram, static_cast<std::int32_t>(ctx->r5)); break;
    default: break;
    }
    ctx->r2 = static_cast<gpr>(answer);
}

// During the update that takes the player over the line.
void lambo_ghost_lap_done(int player, int ticks, const std::optional<course::Key>& course) {
    if (player != 0) return;
    finished = ticks;
    finished_on = course;
}

// After each update and its picture. The lap's clock runs with the renderer and can be an
// update early or late, so a lap is counted here in updates.
void lambo_ghost_tick(std::uint8_t* rdram) {
    const int done = std::exchange(finished, 0);
    const bool racing = half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) == kRaceState && half(rdram, kPhase) == race::Racing && half(rdram, kPauseMenu) == 0;
    if (!is_trial(rdram) || (!racing && !done)) return;
    // A lap starts with the green light or at the line. A save state brings the number of
    // another recording, and the rest of that lap is not kept.
    if (word(rdram, kRecording) == 0) begin(rdram);
    recording &= word(rdram, kRecording) == recordings && updates(rdram) == int(lap.samples.size()) &&
        updates(rdram) < kLongestLap * kUpdatesPerSecond && !cheats::enabled(cheats::Cheat::FreezeLapTimers);
    const Sample now = sample(rdram);
    before_line = now.pose.real[pose::Progress] > 50 && (updates(rdram) <= 1 || before_line);
    if (recording) lap.samples.push_back(now);
    const double seconds = done ? 0.0 : double(updates(rdram)) / kUpdatesPerSecond;
    if (done) {
        if (recording && finished_on && lap.samples.size() > 2) finish(rdram, done, *finished_on);
        begin(rdram);
        lap.samples.push_back(now);
    }
    put(rdram, kLapUpdates, std::uint32_t(updates(rdram) + 1));

    race::GhostCar shown;
    if (may_show && rival) {
        const pose::Pose place = at(*rival, seconds);
        shown = {seconds <= length(*rival), place.real[pose::X] / 100, place.real[pose::Z] / 100,
            gap(*rival, seconds, now.pose.real[pose::Progress], before_line), rival->header.ticks, rival->header.driver};
    }
    race::show_ghost(shown);
}
