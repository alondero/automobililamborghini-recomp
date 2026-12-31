// The showroom: camera, engine, what it reads from the menu, and when it is open.
#include "lambo_showroom.h"
#include "lambo_camera_control.h"
#include "lambo_config.h"
#include "lambo_engine_audio.h"
#include "lambo_guest_calls.h"
#include "lambo_hud_style.h"
#include "lambo_vehicle.h"
#include "recomp.h"
#include "../guest/showroom.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace lambo::showroom;
static int setting = 1, reflections_setting = 1;
namespace lambo::config { int choice(Choice which) { return which == Choice::Showroom ? setting : which == Choice::CarReflections ? reflections_setting : 0; } }

namespace lambo::camera { std::optional<Angles> parse_orbit(const char*) { return Angles{-40, 12}; } } // tests/test_camera_control.cpp

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) { std::fprintf(stderr, "FAIL %s\n", message.c_str()); std::exit(1); }
}
gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
constexpr std::uint32_t kState = LAMBO_GUEST_GAME_STATE_ADDR, kScreen = 0x80098560u, kItems = 0x801EA8A0u, kWords = 0x801E9FB0u, kPads = 0x800A39E0u;
constexpr float kUpdate = 1.0f / 30;

void check_stage() {
    Stage stage;
    for (int i = 0; i < 300; ++i) stage.step({}, kUpdate);
    require(stage.turntable() > 100 && stage.turntable() < 150, "the turntable goes round in about 26 seconds");
    const float yaw = stage.yaw(), before = stage.turntable();
    Input look;
    look.turn = 1;
    look.tilt = 1;
    for (int i = 0; i < 90; ++i) stage.step(look, kUpdate);
    require(stage.yaw() != yaw && stage.pitch() == 48, "the stick turns the camera, not above the roof lights");
    require(stage.turntable() - before < 15, "the turntable waits meanwhile");
    look.tilt = -1;
    for (int i = 0; i < 90; ++i) stage.step(look, kUpdate);
    require(stage.pitch() == 2 && stage.eye()[1] > -0.62f, "nor below the floor");
    Input close;
    close.close_up = true;
    for (int i = 0; i < 60; ++i) stage.step(close, kUpdate);
    require(stage.distance() > 4 && stage.distance() < 4.6f, "a close-up stays outside the car");
    Input wheel;
    wheel.wheel = 100;
    stage.step(wheel, kUpdate);
    for (int i = 0; i < 60; ++i) stage.step({}, kUpdate);
    require(stage.distance() > 4 && stage.distance() < 4.6f, "so does the mouse wheel, and it stays");
    float last = stage.turntable();
    int jumps = 0;
    for (int i = 0; i < 2000; ++i) {
        stage.step({}, kUpdate);
        if (std::abs(std::remainder(stage.turntable() - last, 360.0f)) > 1) ++jumps;
        last = stage.turntable();
        require(last >= 0 && last < 360, "the angle fits the game's field");
    }
    require(jumps == 0, "the turntable is smooth across a full turn");
}

void check_engine() {
    for (int category = 0; category < 8; ++category) {
        const auto& car = lambo::engine_audio::profile(category);
        RevEngine engine;
        for (int i = 0; i < 30; ++i) engine.step(false, car.idle_rpm, car.redline_rpm, kUpdate);
        require(!engine.running(), "silent until it is revved");
        float highest = 0, last = 0;
        int to_limit = 0, drops = 0;
        for (int i = 0; i < 90; ++i) {
            engine.step(true, car.idle_rpm, car.redline_rpm, kUpdate);
            if (highest < car.redline_rpm) ++to_limit;
            if (engine.rpm() < last) ++drops;
            last = engine.rpm();
            highest = std::max(highest, last);
        }
        require(to_limit > 10 && to_limit < 60, std::string(car.name) + " takes a moment to the limiter");
        require(highest >= car.redline_rpm && highest <= car.redline_rpm * 1.021f && drops > 3, "the limiter holds it");
        for (int i = 0; i < 100; ++i) engine.step(false, car.idle_rpm, car.redline_rpm, kUpdate);
        require(engine.running() && std::abs(engine.rpm() - car.idle_rpm) < car.idle_rpm * 0.1f, "it falls back to idle");
        for (int i = 0; i < 90; ++i) engine.step(false, car.idle_rpm, car.redline_rpm, kUpdate);
        require(!engine.running() && engine.rpm() == 0, "and is switched off after a while");
    }
}

struct Menu {
    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x800000);
    std::uint8_t* rdram = memory.data();
    void text(int number, const char* words) {
        const std::uint32_t where = 0x80400000u + std::uint32_t(number) * 32;
        MEM_W(0, at(kWords + std::uint32_t(number) * 4)) = std::int32_t(where);
        for (std::uint32_t i = 0; words[i] || i == 0; ++i) { MEM_B(0, at(where + i)) = words[i]; MEM_B(0, at(where + i + 1)) = 0; }
    }
    void item(int index, int kind, int availability, int label, std::uint32_t value = 0) {
        const gpr record = at(kItems + std::uint32_t(index) * 32);
        MEM_H(0, record) = std::int16_t(kind);
        MEM_H(2, record) = std::int16_t(availability);
        MEM_W(8, record) = std::int32_t(value);
        MEM_H(0x18, record) = std::int16_t(label);
    }
    Menu() {
        MEM_H(0, at(kState)) = 6;
        MEM_H(0, at(kScreen)) = 13;
        MEM_H(0x30, at(kScreen)) = 255;
        MEM_H(0x2E, at(kScreen)) = 1;
        MEM_H(0, at(0x800CE6A6u)) = 1;
        MEM_H(0, at(LAMBO_GUEST_PLAYER_COUNT_ADDR)) = 1;
        MEM_H(0, at(0x800A2BE2u)) = 100;
        MEM_H(0, at(LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR)) = 5;
        MEM_H(0, at(0x8013D490u + 5 * 24)) = 3;
        text(1, "SELECT"); text(2, "GEAR BOX"); text(3, "AUTOMATIC"); text(4, "MANUAL<&");
        item(0, 4, 0, 0); item(1, 1, 1, 1); item(2, 5, 2, 0); item(3, 1, -1, 2);
        item(4, 0, 0, 0, 0x80500000u);
        MEM_H(0x1A, at(kItems + 4 * 32)) = 3;
        MEM_H(0x1C, at(kItems + 4 * 32)) = 4;
        MEM_H(0, at(0x80500000u)) = 1;
        item(5, -1, 0, 0);
    }
    float ask(int part) {
        recomp_context ctx{};
        ctx.r4 = part;
        lambo_showroom(rdram, &ctx);
        return ctx.f0.fl;
    }
};

void check_menu() {
    Menu menu;
    std::uint8_t* rdram = menu.rdram;
    tick(rdram);
    require(!active() && !latest().valid && menu.ask(SHOWROOM_OPEN) == 0, "without a frontend the original screen stays");
    lambo::hud::native_ready = true;
    tick(rdram);
    Snapshot now = latest();
    require(active() && now.valid && menu.ask(SHOWROOM_OPEN) == 1, "open");
    require(now.category == 3 && now.players == 1 && now.shown == 1, "the chosen car");
    require(now.items.size() == 5 && now.items[1].text == "SELECT" && now.items[1].selected && !now.items[0].selected, "the game's items");
    require(now.items[0].kind == Item::Previous && now.items[2].kind == Item::Next && !now.items[3].available, "arrows and a locked item");
    require(now.items[4].kind == Item::Value && now.items[4].text == "MANUAL", "the value beside the button, without markup");
    require(now.rpm == 0, "no engine yet");

    MEM_H(0, at(kPads)) = 0x0010;
    for (int i = 0; i < 45; ++i) tick(rdram);
    now = latest();
    require(now.engine_offered && now.rpm > lambo::engine_audio::profile(3).redline_rpm * 0.8f && now.redline == lambo::engine_audio::profile(3).redline_rpm, "R revs the chosen car");
    std::vector<std::int16_t> sound(22050 / 10 * 2);
    const auto loudest = [&] {
        int peak = 0;
        std::fill(sound.begin(), sound.end(), std::int16_t(0));
        lambo::engine_audio::mix(sound.data(), sound.size() / 2, 22050, 1);
        for (const std::int16_t v : sound) peak = std::max(peak, std::abs(int(v)));
        return peak;
    };
    for (int i = 0; i < 4; ++i) loudest();
    require(loudest() > 1000, "and it is heard");
    MEM_H(0, at(kScreen)) = 21;
    tick(rdram);
    require(!active() && !latest().valid && menu.ask(SHOWROOM_OPEN) == 0, "the next screen closes the showroom");
    for (int i = 0; i < 8; ++i) loudest();
    require(loudest() < 20, "and the engine stops");

    MEM_H(0, at(kScreen)) = 13;
    MEM_H(0, at(kState)) = 8;
    tick(rdram);
    require(!active(), "a race keeps the number of the last screen");
    MEM_H(0, at(kState)) = 6;
    setting = 0;
    tick(rdram);
    require(!active() && menu.ask(SHOWROOM_OPEN) == 0, "not with Original");
    setting = 1;

    lambo::showroom::fix_view("-40:12");
    const float x = menu.ask(SHOWROOM_EYE_X);
    for (int i = 0; i < 60; ++i) tick(rdram);
    require(x < -4 && menu.ask(SHOWROOM_EYE_X) == x && menu.ask(SHOWROOM_TURN) == 0, "a test run holds the camera and the car");

    // Whatever the guest holds, reading it stays inside its memory.
    MEM_W(0, at(kWords + 4)) = 0x12345678;
    MEM_W(8, at(kItems + 4 * 32)) = -4;
    MEM_H(0x18, at(kItems + 3 * 32)) = 30000;
    MEM_H(0, at(LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR)) = -300;
    MEM_H(0, at(0x800CE6A6u)) = 90;
    tick(rdram);
    now = latest();
    require(now.valid && now.items.size() == 5 && now.items[1].text.empty(), "bad addresses give empty words");
}

void check_hall() {
    require(hall(0).gain == 0 && hall(1).gain > hall(0.5f).gain && hall(0.5f).gain > 0 && hall(1).ambient[0] > hall(0).ambient[0], "the lights come up");
    for (const Lamp& lamp : hall(1).lamps) {
        const auto& d = lamp.direction;
        require(std::abs(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] - 1) < 1e-4f && d[1] < -0.5f, "lamps shine down at the car");
    }
    const auto scene = reflections();
    require(scene && scene == reflections() && scene->panorama->pixels.size() == 256 * 128 * 4, "one picture of the hall");
    reflections_setting = 0;
    require(!reflections(), "none while reflections are off");
}
} // namespace

int main() {
    check_stage();
    check_engine();
    check_menu();
    check_hall();
    std::puts("PASS showroom");
}
