#include "lambo_showroom.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>

#include "lambo_camera_control.h"
#include "lambo_config.h"
#include "lambo_engine_audio.h"
#include "lambo_guest_calls.h"
#include "lambo_hud_style.h"
#include "lambo_log.h"
#include "lambo_vehicle.h"
#include "recomp.h"
#include "../guest/showroom.h"

namespace lambo::showroom {
namespace {

// Fragile bridge: the menu's fixed USA globals, as guest/menu_input.h and
// guest/symbols.ld name them. Halfwords unless noted, read on the game thread through
// MEM_H and MEM_B only. Indexes and addresses are bounded before use, so a wrong value
// gives an empty overlay. Nothing is written.
constexpr std::uint32_t kMenuState = 0x80098560u, kNextItem = kMenuState + 0x2E, kTransition = kMenuState + 0x30, kPort = kMenuState + 0x4E;
constexpr std::uint32_t kCarItems = 0x801EA8A0u, kItemSize = 32, kWords = 0x801E9FB0u, kWordCount = 160;
constexpr std::uint32_t kChoosing = 0x800CE6A6u, kModelDescriptors = 0x8013D490u, kMph = 0x800CE802u, kEffectsVolume = 0x800A2BE2u;
constexpr std::uint32_t kHeld = 0x800A39E0u, kPadSize = 6; // MenuPad: buttons first
constexpr int kFirstScreen = 13, kLastScreen = 17, kMaximumItems = 12, kModels = 24, kSettled = 200;
constexpr int kZ = 0x2000, kR = 0x0010, kCUp = 8, kCDown = 4, kCLeft = 2, kCRight = 1;
constexpr float kUpdate = 1.0f / 30, kPi = 3.14159265f;
constexpr float kEngineGain = 18000.0f / 32767; // guest/engine_update.c plays a player's car at this

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
std::uint32_t word(std::uint8_t* rdram, std::uint32_t address) { return static_cast<std::uint32_t>(MEM_W(0, at(address))); }
bool in_memory(std::uint32_t address) { return address >= 0x80000000u && address < 0x80800000u - 64; }

std::string text_of(std::uint8_t* rdram, int number) {
    if (number < 0 || number >= int(kWordCount)) return {};
    const std::uint32_t from = word(rdram, kWords + std::uint32_t(number) * 4);
    std::string text;
    if (!in_memory(from)) return text;
    for (std::uint32_t i = 0; i < 24; ++i) {
        const int c = MEM_BU(0, at(from + i));
        if (c < 32 || c > 126) break;
        if (c != '<' && c != '>' && c != '&') text += char(c); // it goes into a document
    }
    return text;
}

// enum menu_item_kind of guest/menu_input.h. A negative kind ends the list.
std::vector<Item> read_items(std::uint8_t* rdram) {
    std::vector<Item> items;
    const int selected = half(rdram, kNextItem);
    for (int i = 0; i < kMaximumItems; ++i) {
        const std::uint32_t record = kCarItems + std::uint32_t(i) * kItemSize;
        const int kind = half(rdram, record);
        if (kind < 0) break;
        Item item;
        item.selected = i == selected;
        item.available = half(rdram, record + 2) >= 0;
        if (kind == 0) {
            item.kind = Item::Value;
            const std::uint32_t value = word(rdram, record + 8);
            const int choice = in_memory(value) ? half(rdram, value) : 0;
            if (choice >= 0 && choice < 3) item.text = text_of(rdram, half(rdram, record + 0x1A + std::uint32_t(choice) * 2));
        } else if (kind == 4 || kind == 5) {
            item.kind = kind == 4 ? Item::Previous : Item::Next;
        } else {
            item.text = text_of(rdram, half(rdram, record + 0x18));
        }
        items.push_back(std::move(item));
    }
    return items;
}

std::atomic_int player_now{0};
std::mutex mutex;
Snapshot newest;            // under the mutex, like the two below
Input pointer;
float stick_x = 0, stick_y = 0;

// Game thread only.
Stage stage;
RevEngine engine;
int engine_model = -1;
bool engine_started = false;
float shown_now = 0;
bool fixed = false;         // by a test run

void silence() {
    if (engine_started) lambo::engine_audio::stop(0);
    engine_started = false;
    engine.stop();
}

void sound(std::uint8_t* rdram, int category, int model, bool held) {
    namespace audio = lambo::engine_audio;
    if (model != engine_model) silence();
    engine_model = model;
    const audio::Profile& car = audio::profile(category);
    engine.step(held, car.idle_rpm, car.redline_rpm, kUpdate);
    if (!engine.running()) { silence(); return; }
    audio::Control control;
    control.rpm = engine.rpm();
    control.throttle = engine.throttle();
    control.profile = category;
    control.pitch = 0.1f + control.rpm * 1.5f / (8000 - car.idle_rpm);
    control.gain = kEngineGain * engine.gain() * std::clamp(float(half(rdram, kEffectsVolume)) * 0.01f, 0.0f, 1.0f);
    if (!engine_started) {
        audio::start(0, control, 0);
        LAMBO_LOG_INFO("showroom", "engine on: %s\n", car.name);
    }
    engine_started = true;
    audio::publish(0, audio::set_pitch | audio::set_gain | audio::set_pan | audio::set_vehicle, control);
}

float ease(float seconds, float settle) { return 1 - std::exp(-seconds / settle); }
} // namespace

void Stage::step(const Input& input, float seconds) {
    const bool touched = input.turn != 0 || input.tilt != 0 || input.drag_x != 0 || input.drag_y != 0;
    // Degrees a second. The camera keeps some of its swing when the stick is let go.
    const float quick = ease(seconds, input.turn != 0 || input.tilt != 0 ? 0.10f : 0.28f);
    yaw_speed_ += (input.turn * 130 - yaw_speed_) * quick;
    pitch_speed_ += (input.tilt * 55 - pitch_speed_) * quick;
    yaw_ = std::remainder(yaw_ + yaw_speed_ * seconds - input.drag_x * 0.28f, 360.0f);
    pitch_ = std::clamp(pitch_ + pitch_speed_ * seconds + input.drag_y * 0.16f, 2.0f, 48.0f);

    zoom_ = std::clamp(zoom_ + input.wheel * 0.14f, 0.0f, 1.0f);
    const float zoom = input.close_up ? 1.0f : zoom_;
    distance_ += (6.7f - 2.4f * zoom - distance_) * ease(seconds, 0.22f);

    // The turntable waits while the player looks round, so that the two do not fight.
    idle_ = touched ? 0 : idle_ + seconds;
    turn_speed_ += ((idle_ > 1.5f ? 1.0f : 0.0f) - turn_speed_) * ease(seconds, 0.6f);
    turn_ = std::fmod(turn_ + turn_speed_ * 14 * seconds, 360.0f);
}

std::array<float, 3> Stage::eye() const {
    const float yaw = yaw_ * kPi / 180, pitch = pitch_ * kPi / 180;
    return {distance_ * std::cos(pitch) * std::sin(yaw), distance_ * std::sin(pitch) - 0.25f, distance_ * std::cos(pitch) * std::cos(yaw)};
}

void RevEngine::step(bool held, float idle_rpm, float redline_rpm, float seconds) {
    if (!held && gain_ == 0) return;
    if (gain_ == 0) rpm_ = idle_rpm * 0.6f; // the starter
    idle_for_ = held ? 0 : idle_for_ + seconds;
    gain_ = std::clamp(gain_ + (idle_for_ > 4 ? -seconds / 1.2f : seconds / 0.08f), 0.0f, 1.0f);
    if (gain_ == 0) { stop(); return; }
    cut_ = std::max(0.0f, cut_ - seconds);
    if (rpm_ >= redline_rpm) cut_ = 0.07f;  // the limiter
    const float wanted = held && cut_ == 0 ? 1.0f : 0.0f;
    throttle_ += (wanted - throttle_) * ease(seconds, 0.05f);
    // Full throttle takes about a second from idle to the limiter; an unloaded engine falls more slowly.
    rpm_ += throttle_ * redline_rpm * 1.35f * seconds;
    rpm_ += (idle_rpm - rpm_) * (1 - throttle_) * ease(seconds, 0.55f);
    rpm_ = std::clamp(rpm_, idle_rpm * 0.6f, redline_rpm * 1.02f);
}

Snapshot latest() {
    std::lock_guard lock(mutex);
    return newest;
}
int choosing_player() { return player_now.load(std::memory_order_acquire); }
void publish_stick(float x, float y) {
    std::lock_guard lock(mutex);
    stick_x = x;
    stick_y = y;
}
void drag(float x, float y) {
    std::lock_guard lock(mutex);
    pointer.drag_x += x;
    pointer.drag_y += y;
}
void wheel(float notches) {
    std::lock_guard lock(mutex);
    pointer.wheel += notches;
}

Hall hall(float shown) {
    // The lights come up when the hall opens.
    const float light = shown * shown * (3 - 2 * shown);
    Hall result;
    result.ambient = {0.08f + 0.32f * light, 0.08f + 0.33f * light, 0.10f + 0.36f * light};
    result.color = {0.44f, 0.42f, 0.38f};
    result.gain = 0.8f * light;
    const std::array<std::array<float, 3>, kLamps> places{{{3.6f, 5.2f, 4.2f}, {-4.4f, 5.0f, 2.2f}, {0.6f, 5.6f, -4.8f}}};
    for (std::size_t i = 0; i < places.size(); ++i) {
        const auto& p = places[i];
        const float length = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        result.lamps[i] = {p, {-p[0] / length, -p[1] / length, -p[2] / length}, 16.0f, 0.90f};
    }
    return result;
}

std::shared_ptr<const lambo::paint::Scene> reflections() {
    if (lambo::config::choice(lambo::config::Choice::CarReflections) == 0) return {};
    static const std::shared_ptr<const lambo::paint::Scene> scene = [] {
        using lambo::paint::Panorama;
        auto picture = std::make_shared<Panorama>();
        picture->pixels.resize(std::size_t(Panorama::kWidth) * Panorama::kHeight * 4);
        const auto edge = [](float x, float low, float high, float soft) {
            return std::clamp((x - low) / soft, 0.0f, 1.0f) * std::clamp((high - x) / soft, 0.0f, 1.0f);
        };
        for (int y = 0; y < Panorama::kHeight; ++y)
            for (int x = 0; x < Panorama::kWidth; ++x) {
                const float up = 90 - (float(y) + 0.5f) * 180 / Panorama::kHeight, around = (float(x) + 0.5f) * 360 / Panorama::kWidth;
                // Three long light boxes above the car, and a thin strip of light on the wall.
                float light = 0;
                for (int box = 0; box < 3; ++box) light = std::max(light, edge(std::fmod(around + 360 - float(box) * 120, 360.0f), 18, 92, 9) * edge(up, 34, 62, 6));
                light = std::max(light, 0.55f * edge(up, 5, 10, 2));
                const float hall = up > 0 ? 0.055f + 0.05f * std::exp(-up / 12) : 0.05f + 0.10f * std::clamp(-up / 60, 0.0f, 1.0f);
                const std::array<float, 3> color{hall * 0.9f + light, hall * 0.95f + light * 0.98f, hall * 1.15f + light * 0.95f};
                std::uint8_t* pixel = &picture->pixels[(std::size_t(y) * Panorama::kWidth + std::size_t(x)) * 4];
                for (int c = 0; c < 3; ++c) pixel[c] = std::uint8_t(std::lround(std::clamp(color[std::size_t(c)], 0.0f, 1.0f) * 255));
                pixel[3] = 255;
            }
        auto result = std::make_shared<lambo::paint::Scene>();
        result->panorama = picture;
        result->sun = {0.48f, 0.68f, 0.55f};
        result->sun_light = 0.6f;
        result->outdoors.fill(1.0f);
        return result;
    }();
    return scene;
}

bool draws(std::uint8_t* rdram) {
    const int state = half(rdram, LAMBO_GUEST_GAME_STATE_ADDR), screen = half(rdram, kMenuState);
    // The menu's own states; a race and its loading keep the number of the last screen.
    const bool menu = state == 6 || state == 10 || state == 12 || state == 14 || state == 16;
    return menu && screen >= kFirstScreen && screen <= kLastScreen && lambo::hud::native_ready.load(std::memory_order_acquire) &&
        lambo::config::choice(lambo::config::Choice::Showroom) == 1;
}
float shown() { return shown_now; }

void fix_view(const char* text) {
    const auto angles = lambo::camera::parse_orbit(text);
    if (!angles) return;
    fixed = true;
    stage = Stage(angles->yaw, angles->pitch);
}

void tick(std::uint8_t* rdram) {
    Input input;
    {
        std::lock_guard lock(mutex);
        input = pointer;
        pointer = {};
        input.turn = stick_x;
        input.tilt = -stick_y;
    }
    if (!draws(rdram)) {
        if (screen_open.exchange(false)) {
            silence();
            if (!fixed) stage = {};
            shown_now = 0;
            std::lock_guard lock(mutex);
            newest = {};
            stick_x = stick_y = 0;
        }
        return;
    }
    const int player = std::clamp(half(rdram, kChoosing) - 1, 0, 3);
    player_now.store(player, std::memory_order_release);
    screen_open.store(true, std::memory_order_release);
    const int port = std::clamp(half(rdram, kPort), 0, 3);
    const int buttons = half(rdram, kHeld + std::uint32_t(port) * kPadSize);
    if (input.turn == 0 && input.tilt == 0) {
        input.turn = float(((buttons & kCRight) != 0) - ((buttons & kCLeft) != 0));
        input.tilt = float(((buttons & kCUp) != 0) - ((buttons & kCDown) != 0));
    }
    input.close_up = buttons & kZ;
    input.rev = buttons & kR;
    static bool asked = false;
    if (!asked) {
        asked = true;
        if (const char* text = std::getenv("LAMBO_CAMERA_ORBIT")) fix_view(text);
    }
    if (!fixed) stage.step(input, kUpdate);
    shown_now = std::clamp(float(half(rdram, kTransition)) / kSettled, 0.0f, 1.0f);

    Snapshot now;
    const int model = std::clamp(half(rdram, LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR + std::uint32_t(player) * LAMBO_GUEST_PLAYER_MODEL_CURSOR_STRIDE), 0, kModels - 1);
    now.category = std::clamp(half(rdram, kModelDescriptors + std::uint32_t(model) * 24), 0, int(lambo::engine_audio::profile_count) - 1);
    now.engine_offered = lambo::engine_audio::enabled();
    if (now.engine_offered) sound(rdram, now.category, model, input.rev);
    else silence();
    now.valid = true;
    now.player = player;
    now.players = std::clamp(half(rdram, LAMBO_GUEST_PLAYER_COUNT_ADDR), 1, 4);
    now.difficulty = half(rdram, LAMBO_GUEST_MENU_DIFFICULTY_ADDR) == 1;
    now.mph = half(rdram, kMph) == 1;
    now.shown = shown_now;
    now.items = read_items(rdram);
    now.rpm = engine.running() ? engine.rpm() : 0;
    now.redline = lambo::engine_audio::profile(now.category).redline_rpm;
    static bool at_limit = false;
    if (const bool limit = now.rpm > 0.9f * now.redline; limit != at_limit) {
        at_limit = limit;
        LAMBO_LOG_INFO("showroom", "rpm=%.0f redline=%.0f\n", now.rpm, now.redline);
    }
    std::lock_guard lock(mutex);
    newest = std::move(now);
}

} // namespace lambo::showroom

// One enum showroom_part in a0, a number in f0.
extern "C" void lambo_showroom(uint8_t* rdram, recomp_context* ctx) {
    using namespace lambo::showroom;
    const auto eye = stage.eye();
    float value = 0;
    switch (static_cast<std::int32_t>(ctx->r4)) {
    case SHOWROOM_OPEN: value = draws(rdram) ? 1.0f : 0.0f; break;
    case SHOWROOM_EYE_X: value = eye[0]; break;
    case SHOWROOM_EYE_Y: value = eye[1]; break;
    case SHOWROOM_EYE_Z: value = eye[2]; break;
    case SHOWROOM_TURN: value = stage.turntable(); break;
    default: break;
    }
    ctx->f0.fl = value;
}
