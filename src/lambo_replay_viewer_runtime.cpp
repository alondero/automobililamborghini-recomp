// Guest memory side of the replay and the photo mode (docs/ghosts-and-replay.md). Game
// thread only, except status(). The race stands still while it is watched: each frame keeps
// the records that the picture needs, puts the recorded ones in their place, and gives the
// own ones back after the graphics task has been handed over.
#include "lambo_replay_viewer.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>

#include "lambo_camera_projection.h"
#include "lambo_car_card.h"
#include "lambo_config.h"
#include "lambo_course.h"
#include "lambo_engine_audio.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_photo_mode.h"
#include "lambo_race_field.h"
#include "lambo_vehicle.h"
#include "rt64_extended_gbi.h"
#include "ultramodern/ultramodern.hpp"
#include "../guest/watch_request.h"

namespace lambo::viewer {
namespace {

// Guest contract. Owner: the game thread. Names: guest/guest_globals.h and guest/race_records.h.
constexpr std::uint32_t kPads = 0x800A39E0u;            // four of: buttons (16 bits), stick x and y (8 each), 2 unused
constexpr std::uint32_t kPressed = 0x800A3A00u, kConsumed = 0x800A39F8u; // 16 bits for each port
constexpr std::uint32_t kPhase = 0x800CE6B0u, kPauseMenu = 0x800CE808u, kFieldSize = 0x800CE7ACu, kFadeStep = 0x800A2D04u;
constexpr std::uint32_t kEffectsVolume = 0x800A2BE2u;   // percent
constexpr std::uint32_t kCursor = 0x800A39CCu;          // of the display list
constexpr std::uint32_t kCameraDistance = 0x80900100u, kVehicleOf = 0x80901100u; // 16 bits for each racer
constexpr std::uint32_t kTapeSize = 0x809015D4u, kTapeNumber = 0x809015D8u;      // 32 bits; the port's, in save states
constexpr int kRace = 8, kPauseOff = 0, kPauseMenuOpen = 1, kPauseWatch = 4;
constexpr int kChaseDistance = 900, kHoodDistance = 100; // less than 101 is a camera inside the car

// What a watched frame changes and gives back: the camera and racer tables with the cars and
// their parts, the controllers, the player count and the phase.
struct Range { std::uint32_t at, bytes; };
constexpr Range kKept[]{{0x80900000u, 0x20000u}, {kPads, 24}, {LAMBO_GUEST_PLAYER_COUNT_ADDR, 4}, {kPhase & ~3u, 4}};

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
std::int16_t& half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
std::int32_t& word(std::uint8_t* rdram, std::uint32_t address) { return MEM_W(0, at(address)); }

Tape tape;
Viewer viewer;
std::uint32_t tapes = 0;
bool cleared = true;            // the next update starts a tape
int opened_from = kPauseOff;
std::vector<std::uint8_t> kept;
std::shared_ptr<const Effects> effects_now;
bool was_cut = false, after_watching = false;
int saved_for = 0;              // updates that the last message stays
int flash_for = 0;
std::string saved;
std::array<engine_audio::Control, engine_audio::voice_count> engines;
vfx::Effects shown;             // the tape's own, stepped up to this update
std::int64_t shown_at = -1;

std::atomic<bool> open_now{false};
std::mutex status_mutex;
Status shared_status;

void give_back(std::uint8_t* rdram) {
    if (kept.empty()) return;
    std::size_t from = 0;
    for (const Range& range : kKept) {
        std::memcpy(&word(rdram, range.at), kept.data() + from, range.bytes);
        from += range.bytes;
    }
    kept.clear();
}
void keep(std::uint8_t* rdram) {
    give_back(rdram);
    for (const Range& range : kKept) {
        const auto* from = reinterpret_cast<const std::uint8_t*>(&word(rdram, range.at));
        kept.insert(kept.end(), from, from + range.bytes);
    }
}

// ---- Recording ------------------------------------------------------------------------

std::vector<Entry> entries(std::uint8_t* rdram) {
    std::vector<Entry> out;
    const race::Snapshot race = race::read_snapshot(rdram);
    const int field = std::clamp(int(half(rdram, kFieldSize)), 0, 16);
    for (int racer = 1; racer <= field; ++racer) {
        Entry entry;
        entry.racer = racer;
        entry.object = half(rdram, kVehicleOf + std::uint32_t(racer) * 2);
        pose::Pose unused;
        if (!pose::read(rdram, entry.object, racer, unused)) continue;
        const std::uint32_t record = LAMBO_VEHICLE_BASE + std::uint32_t(entry.object) * std::uint32_t(sizeof(LamboVehicleRecord));
        entry.category = half(rdram, record + offsetof(LamboVehicleRecord, category));
        const int channel = half(rdram, record + offsetof(LamboVehicleRecord, channel));
        entry.player = channel >= 1 && channel <= race::kPlayers;
        const auto* stats = car_card::stats_for_category(entry.category);
        entry.name = entry.player ? race.player[std::size_t(channel - 1)].name : stats ? stats->name : "";
        out.push_back(std::move(entry));
    }
    return out;
}

void forget() {
    tape.clear();
    effects_now.reset();
    cleared = true;
}

void record(std::uint8_t* rdram) {
    const auto size = std::uint32_t(word(rdram, kTapeSize));
    if (!cleared && (std::uint32_t(word(rdram, kTapeNumber)) != tapes || size > tape.total())) cleared = true; // a saved state of another race
    if (cleared) {
        tape.begin(entries(rdram));
        word(rdram, kTapeNumber) = std::int32_t(++tapes);
        cleared = false;
    } else if (size < tape.total()) {
        tape.cut(size);
    }
    Frame frame;
    for (const Entry& entry : tape.entries()) {
        pose::Pose pose;
        if (!pose::read(rdram, entry.object, entry.racer, pose)) return forget();
        frame.cars.push_back(pose);
    }
    frame.effects = std::exchange(effects_now, nullptr);
    tape.add(std::move(frame));
    word(rdram, kTapeSize) = std::int32_t(tape.total());
}

// ---- The engine of the watched car -------------------------------------------------------

void hear(std::uint8_t* rdram) {
    if (!engine_audio::enabled()) return;
    const pose::Pose car = tape.at(std::size_t(viewer.car()), viewer.time());
    const Shot& shot = viewer.shot();
    const float away = shot.hood ? 0 : std::hypot(shot.eye[0] - car.real[pose::X], shot.eye[2] - car.real[pose::Z]) / 100;
    const float rate = float(viewer.rate());
    engine_audio::Control control;
    // Slower time is a lower sound, but something of the engine is left.
    control.rpm = std::max(float(car.whole[pose::EngineSpeed]) * (0.4f + 0.6f * rate), 400.0f);
    control.throttle = std::clamp(float(car.whole[pose::Throttle]) / 100, 0.0f, 1.0f);
    control.gain = rate > 0 ? 18000.0f / 32767 * float(half(rdram, kEffectsVolume)) * 0.01f / (1 + away / 15) : 0;
    control.pan = 0.5f;
    control.profile = tape.entries()[std::size_t(viewer.car())].category;
    engine_audio::publish(0, engine_audio::set_gain | engine_audio::set_pan | engine_audio::set_vehicle, control);
}
void keep_engines() {
    for (std::size_t voice = 0; voice < engines.size(); ++voice) {
        engines[voice] = engine_audio::current(voice);
        engine_audio::publish(voice, engine_audio::set_gain, {});
    }
}
void give_back_engines() {
    constexpr unsigned all = engine_audio::set_pitch | engine_audio::set_gain | engine_audio::set_pan | engine_audio::set_vehicle;
    for (std::size_t voice = 0; voice < engines.size(); ++voice) engine_audio::publish(voice, all, engines[voice]);
}

// ---- Watching --------------------------------------------------------------------------

Input read_input(std::uint8_t* rdram) {
    Input out;
    for (std::uint32_t port = 0; port < 4; ++port) {
        out.held |= std::uint16_t(half(rdram, kPads + port * 6));
        const float x = float(MEM_B(2, at(kPads + port * 6))) / 80, y = float(MEM_B(3, at(kPads + port * 6))) / 80;
        if (std::fabs(x) > std::fabs(out.x)) out.x = std::clamp(x, -1.0f, 1.0f);
        if (std::fabs(y) > std::fabs(out.y)) out.y = std::clamp(y, -1.0f, 1.0f);
    }
    return out;
}
// A held button counts as used until the player lets it go.
void use_buttons(std::uint8_t* rdram) {
    for (std::uint32_t port = 0; port < 4; ++port) {
        half(rdram, kConsumed + port * 2) = half(rdram, kPads + port * 6);
        half(rdram, kPressed + port * 2) = 0;
    }
}

int own_car(std::uint8_t* rdram) {
    const int racer = std::clamp(int(half(rdram, 0x800CE7E4u)), 0, 3) + 1; // the player who opened the menu
    for (std::size_t i = 0; i < tape.entries().size(); ++i) if (tape.entries()[i].racer == racer) return int(i);
    return 0;
}

bool open(std::uint8_t* rdram, Mode mode) {
    if (!enabled() || tape.size() == 0) return false;
    opened_from = half(rdram, kPauseMenu);
    viewer.open(mode, tape, own_car(rdram), read_input(rdram).held);
    if (viewer.mode() == Mode::Off) return false;
    shown.reset();              // the tape can be of another race, or cut by a saved state
    shown_at = -1;
    keep_engines();
    saved.clear();
    LAMBO_LOG_INFO("watch", "opened %s at %.2f of %zu updates, %zu cars\n", mode == Mode::Photo ? "photo mode" : "replay", viewer.time(), tape.size(), tape.entries().size());
    return true;
}
void close() {
    if (viewer.mode() == Mode::Off) return;
    viewer.close();
    give_back_engines();
    photo::set_blur({});
    after_watching = true;
    LAMBO_LOG_INFO("watch", "closed\n");
}

void show(std::uint8_t* rdram) {
    const Shot& shot = viewer.shot();
    for (std::size_t i = 0; i < tape.entries().size(); ++i) {
        const Entry& entry = tape.entries()[i];
        if (i == 0) pose::begin_frame(rdram);
        pose::write(rdram, entry.object, entry.racer, tape.at(i, viewer.time()));
    }
    // One whole picture of the watched car, whoever plays.
    half(rdram, LAMBO_GUEST_PLAYER_COUNT_ADDR) = 1;
    half(rdram, kPhase) = race::Racing;
    half(rdram, kVehicleOf + 2) = std::int16_t(tape.entries()[std::size_t(viewer.car())].object);
    half(rdram, kCameraDistance + 2) = shot.hood ? kHoodDistance : kChaseDistance;
    half(rdram, LAMBO_RACER_FIELD(1, pit_view)) = 0;
    for (std::uint32_t port = 0; port < 4; ++port) word(rdram, kPads + (port * 6 & ~3u)) = 0; // the C buttons look back
    word(rdram, kPads + 20) = 0;
}

void publish_status(bool offered) {
    Status now;
    now.mode = viewer.mode();
    now.offered = offered;
    if (std::string news = photo::news(); !news.empty()) { saved = std::move(news); saved_for = 4 * kUpdatesPerSecond; }
    if (saved_for > 0 && --saved_for == 0) saved.clear();
    if (flash_for > 0) --flash_for;
    if (now.mode != Mode::Off) {
        now.playing = viewer.playing();
        now.bar = viewer.bar();
        now.speed = viewer.speed();
        now.seconds = viewer.time() / kUpdatesPerSecond;
        now.length = double(tape.size() - 1) / kUpdatesPerSecond;
        now.camera = name(viewer.camera());
        now.car = tape.entries()[std::size_t(viewer.car())].name;
        now.photo = viewer.photo();
        now.saved = saved;
        now.flash = flash_for > 0;
    }
    open_now.store(now.mode != Mode::Off, std::memory_order_relaxed);
    std::lock_guard lock(status_mutex);
    shared_status = std::move(now);
}

// Whether this frame shows a recorded moment.
bool begin_frame(std::uint8_t* rdram) {
    give_back(rdram);
    if (viewer.mode() == Mode::Off) {
        // A state that was saved while watching.
        if (half(rdram, kPauseMenu) == kPauseWatch) half(rdram, kPauseMenu) = kPauseMenuOpen;
        const int phase = half(rdram, kPhase);
        const bool offered = enabled() && tape.size() > 0 && half(rdram, kPauseMenu) == kPauseOff && half(rdram, kFadeStep) == 0 &&
            (phase == race::Finished || phase == race::TimeOut);
        static bool held = true; // so that a button held over the line opens nothing
        const bool now = (read_input(rdram).held & kL) != 0;
        if (!offered || !now || std::exchange(held, true) || !open(rdram, Mode::Replay)) {
            held = !offered || now;
            publish_status(offered);
            return false;
        }
    }
    half(rdram, kPauseMenu) = kPauseWatch;
    const race::Snapshot race = race::latest();
    viewer.step(read_input(rdram), tape, race.course.get(), course::mirrored.load(std::memory_order_relaxed));
    use_buttons(rdram);
    if (viewer.leaving()) {
        close();
        half(rdram, kPauseMenu) = std::int16_t(opened_from);
        publish_status(false);
        return false;
    }
    const Shot& shot = viewer.shot();
    const float focus = std::hypot(shot.eye[0] - shot.target[0], shot.eye[1] - shot.target[1], shot.eye[2] - shot.target[2]) / 100;
    photo::set_blur({viewer.mode() == Mode::Photo ? float(viewer.photo().blur) / 10 : 0, focus});
    if (viewer.take_shutter()) { photo::take(); flash_for = 4; }
    keep(rdram);
    show(rdram);
    hear(rdram);
    publish_status(false);
    return true;
}

// The stand's own part of the road, because the camera's place is looked for from there.
int camera_sector(std::uint8_t* rdram) {
    const Shot& shot = viewer.shot();
    const int own = tape.at(std::size_t(viewer.car()), viewer.time()).whole[pose::Sector];
    if (!shot.above_ground) return own;
    static std::array<float, 3> known{};
    static int sector = 0;
    static std::uint32_t known_tape = 0;
    if (known == shot.eye && known_tape == tapes) return sector;
    known = shot.eye;
    known_tape = tapes;
    sector = own;
    float nearest = 1e12f;
    for (const Frame& frame : tape.frames()) {
        const pose::Pose& car = frame.cars[std::size_t(viewer.car())];
        const float away = std::hypot(car.real[pose::X] - shot.eye[0], car.real[pose::Z] - shot.eye[2]);
        if (away < nearest) { nearest = away; sector = car.whole[pose::Sector]; }
    }
    (void)rdram;
    return sector;
}
} // namespace

bool enabled() { return config::choice(config::Choice::RaceReplay) == 1; }
bool watching() { return viewer.mode() != Mode::Off; }
float field_of_view() { return watching() ? viewer.shot().view : 0; }
bool from_hood() { return watching() && viewer.shot().hood; }
float speed() { return watching() ? std::fabs(float(tape.at(std::size_t(viewer.car()), viewer.time()).whole[pose::Speed])) * float(viewer.rate()) : 0; }

bool on_screen() { return open_now.load(std::memory_order_relaxed); }

Status status() {
    std::lock_guard lock(status_mutex);
    return shared_status;
}

void record_effects(const std::array<vfx::Car, vfx::kCars>& cars, const std::vector<vfx::Touch>& touches, bool wet) {
    if (!enabled()) return;
    auto out = std::make_shared<Effects>();
    for (std::size_t i = 0; i < cars.size(); ++i) if (cars[i].present) out->cars.emplace_back(int(i), cars[i]);
    out->touches = touches;
    out->wet = wet;
    effects_now = std::move(out);
}

const vfx::Effects& shown_effects(float& ahead) {
    const auto now = std::int64_t(viewer.time());
    ahead = float(viewer.time() - double(now));
    constexpr std::int64_t kBefore = 15 * kUpdatesPerSecond; // for the marks and the smoke that are still there
    if (now < shown_at || now > shown_at + kBefore) {
        shown.reset();
        shown_at = std::max<std::int64_t>(-1, now - kBefore);
    }
    while (shown_at < now) {
        ++shown_at;
        std::array<vfx::Car, vfx::kCars> cars{};
        const Effects none;
        const Effects& then = std::size_t(shown_at) < tape.size() && tape.frames()[std::size_t(shown_at)].effects ? *tape.frames()[std::size_t(shown_at)].effects : none;
        for (const auto& [place, car] : then.cars) cars[std::size_t(place)] = car;
        shown.step(cars, then.touches, then.wet);
    }
    return shown;
}

} // namespace lambo::viewer

using namespace lambo;
using namespace lambo::viewer;

// One enum watch_request in a0; its answer in f0.
extern "C" void lambo_watch(std::uint8_t* rdram, recomp_context* ctx) {
    const Shot& shot = viewer::viewer.shot();
    float answer = 0;
    switch (static_cast<std::int32_t>(ctx->r4)) {
    case WATCH_FRAME: answer = begin_frame(rdram); break;
    case WATCH_OFFERED: answer = enabled() && tape.size() > 0; break;
    case WATCH_REPLAY: answer = open(rdram, Mode::Replay); break;
    case WATCH_PHOTO: answer = open(rdram, Mode::Photo); break;
    case WATCH_HOOD: answer = shot.hood; break;
    case WATCH_SECTOR: answer = float(camera_sector(rdram)); break;
    case WATCH_EYE_X: answer = shot.eye[0]; break;
    case WATCH_EYE_Y: answer = shot.eye[1]; break;
    case WATCH_EYE_Z: answer = shot.eye[2]; break;
    case WATCH_TARGET_X: answer = shot.target[0]; break;
    case WATCH_TARGET_Y: answer = shot.target[1]; break;
    case WATCH_TARGET_Z: answer = shot.target[2]; break;
    case WATCH_ROLL: answer = shot.roll < 0 ? shot.roll + 360 : shot.roll; break;
    case WATCH_ABOVE_GROUND: answer = shot.above_ground; break;
    default: break;
    }
    ctx->f0.fl = answer;
}

// A new graphics task. RT64 moves everything between two pictures, which must not happen
// over a cut: that picture says that it is as new as the screen can show.
void lambo_viewer_task_begin(std::uint8_t* rdram) {
    const bool cut = watching() ? viewer::viewer.cut() : std::exchange(after_watching, false);
    if (!cut && !was_cut) return;
    was_cut = cut;
    GfxCommand commands[2]{};
    gEXEnable(&commands[0]);
    gEXSetRefreshRate(&commands[1], cut ? std::max(ultramodern::get_display_refresh_rate(), 30u) : 0xFFFFu);
    std::uint32_t cursor = std::uint32_t(word(rdram, kCursor));
    for (const GfxCommand& command : commands) {
        word(rdram, cursor) = std::int32_t(command.values.word0);
        word(rdram, cursor + 4) = std::int32_t(command.values.word1);
        cursor += 8;
    }
    word(rdram, kCursor) = std::int32_t(cursor);
}

void lambo_viewer_race_setup() {
    close();
    forget();
}

void lambo_viewer_tick(std::uint8_t* rdram) {
    if (!kept.empty()) {
        // What the picture was made of, for tools/verify_replay.py.
        const Entry& entry = tape.entries()[std::size_t(viewer::viewer.car())];
        pose::Pose car;
        pose::read(rdram, entry.object, entry.racer, car);
        const auto bits = [&](int part) { return std::bit_cast<std::uint32_t>(car.real[std::size_t(part)]); };
        LAMBO_LOG_DEBUG("watch", "shown time=%.2f car=%d camera=%s mode=%d at=%08x,%08x,%08x\n", viewer::viewer.time(), viewer::viewer.car(),
                        name(viewer::viewer.camera()), int(viewer::viewer.mode()), bits(pose::X), bits(pose::Y), bits(pose::Z));
    }
    give_back(rdram);
    if (half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) != kRace) {
        close();
        if (tape.size()) forget();
        publish_status(false);
        return;
    }
    if (watching() || !enabled() || half(rdram, kPauseMenu) != kPauseOff || half(rdram, LAMBO_GUEST_RACE_MODE_ADDR) == race::Demo) return;
    const int phase = half(rdram, kPhase);
    if (phase >= race::Countdown && phase <= race::Finished) record(rdram);
}
