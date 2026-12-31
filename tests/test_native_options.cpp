// Host side of the native option rows: every id reads, steps, saves and wraps.
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#include "json/json.hpp"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_native_options.h"
#include "lambo_setting_choices.h"

namespace {
int applied = 0;
ultramodern::renderer::GraphicsConfig live{};
void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}
}
namespace ultramodern::renderer {
void set_graphics_config(const GraphicsConfig& cfg) { ++applied; live = cfg; }
}
namespace lambo::ui {
std::recursive_mutex& frontend_mutex() { static std::recursive_mutex mutex; return mutex; }
}

int main() {
    namespace options = lambo::native_options;
    namespace port = lambo::config;
    using namespace ultramodern::renderer;
    const auto dir = std::filesystem::temp_directory_path() /
        ("lambo-native-options-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(dir);
    const auto path = dir / "graphics.json";
    std::ofstream(path) << R"({"window_width":1234,"window_height":700,"camera_distance_scale":0.65,
        "draw_distance":2.25,"rr_manual_value":61,"fog_scale":2.35,"res_option":"Original"})";
#if defined(_WIN32)
    _putenv_s("LAMBO_GRAPHICS_CONFIG", path.string().c_str());
#else
    setenv("LAMBO_GRAPHICS_CONFIG", path.c_str(), 1);
#endif
    port::load_and_apply_graphics();
    options::set_supported_antialiasing(1u << uint32_t(Antialiasing::MSAA2X) | 1u << uint32_t(Antialiasing::MSAA4X));

    // Hand-edited values show as CUSTOM and step back into the named list.
    require(options::value(OPTION_WINDOW_SIZE) == WINDOW_SIZE_CUSTOM, "custom window size");
    options::step(OPTION_WINDOW_SIZE, -1);
    require(port::window_size().width == 1920 && port::window_size().height == 1440, "previous from custom is the last size");
    options::step(OPTION_WINDOW_SIZE, 1);
    require(options::value(OPTION_WINDOW_SIZE) == 0 && port::window_size().width == 640, "sizes wrap");
    require(options::value(OPTION_DRAW_DISTANCE) == DRAW_DISTANCE_CUSTOM, "custom draw distance");
    options::step(OPTION_DRAW_DISTANCE, 1);
    require(options::value(OPTION_DRAW_DISTANCE) == 0 && port::global_draw_distance() == 1.0, "named draw distance");

    // Every choice list returns to its start and only passes named entries.
    const std::pair<uint32_t, int> lists[] = {
        {OPTION_WINDOW_SIZE, WINDOW_SIZE_CUSTOM}, {OPTION_ASPECT_RATIO, 2}, {OPTION_HUD_POSITION, 3},
        {OPTION_RESOLUTION, 3}, {OPTION_SUPERSAMPLING, 4}, {OPTION_ANTIALIASING, 3}, {OPTION_FRAME_RATE, 3},
        {OPTION_TRACK_DETAIL, TRACK_DETAIL_CUSTOM}, {OPTION_DRAW_DISTANCE, DRAW_DISTANCE_CUSTOM},
        {OPTION_SPLIT_FOG, 2}, {OPTION_SPLIT_SKY, 2}, {OPTION_CAR_DETAILS, 2}, {OPTION_BLUE_HUD_BAR, 2},
        {OPTION_AUTO_PIT_STOPS, 2}, {OPTION_SLIP_RUMBLE, 2}, {OPTION_TIRE_DISPLAY, 2},
        {OPTION_ARCADE_TIME_BONUS, ARCADE_TIME_BONUS_CHOICES}, {OPTION_WEATHER, WEATHER_CHOICES},
#if !defined(__ANDROID__)
        {OPTION_WINDOW_MODE, 2}, {OPTION_HDR, 2},
#endif
    };
    for (const auto& [id, count] : lists) {
        const std::string name = "option " + std::to_string(id);
        if (id == OPTION_DRAW_DISTANCE) while (options::value(OPTION_TRACK_DETAIL) == 0) options::step(OPTION_TRACK_DETAIL, 1);
        for (const int direction : {1, -1}) {
            const int start = options::value(id);
            for (int i = 0; i < count; ++i) {
                require(options::available(id) || id == OPTION_RESOLUTION, name + " available");
                const int before = options::value(id);
                options::step(id, direction);
                require(options::value(id) != before && options::value(id) >= 0 && options::value(id) < 11, name + " moved");
            }
            require(options::value(id) == start, name + " wraps after " + std::to_string(count));
        }
    }

    // A step never picks a window larger than the display.
    options::set_display_size(1920, 1080);
    for (const int direction : {1, -1})
        for (int i = 0; i < 22; ++i) {
            options::step(OPTION_WINDOW_SIZE, direction);
            require(port::window_size().width <= 1920 && port::window_size().height <= 1080, "window larger than the display");
        }
    options::set_display_size(320, 240);
    const int kept = options::value(OPTION_WINDOW_SIZE);
    options::step(OPTION_WINDOW_SIZE, 1);
    require(options::value(OPTION_WINDOW_SIZE) == kept, "no size fits, so the window stays");

    require(options::value(OPTION_ARCADE_TIME_BONUS) == 0, "Arcade time bonus starts on Hard");
    options::step(OPTION_ARCADE_TIME_BONUS, 1);
    require(options::value(OPTION_ARCADE_TIME_BONUS) == 1 && port::arcade_checkpoint_bonus() == 2,
            "Arcade time bonus steps to Moderate");
    options::step(OPTION_ARCADE_TIME_BONUS, 1);
    require(options::value(OPTION_ARCADE_TIME_BONUS) == 2 && port::arcade_checkpoint_bonus() == 4,
            "Arcade time bonus steps to Easy");
    options::step(OPTION_ARCADE_TIME_BONUS, 1);
    require(options::value(OPTION_ARCADE_TIME_BONUS) == 0 && port::arcade_checkpoint_bonus() == 0,
            "Arcade time bonus wraps to Hard");

    // Numbers land on their step, stop at the limits and keep the saved scale.
    options::step(OPTION_CAMERA_DISTANCE, 1);
    require(options::value(OPTION_CAMERA_DISTANCE) == 70 && port::camera_distance_scale() == 0.7, "65 steps up to 70");
    options::step(OPTION_CAMERA_DISTANCE, -1);
    require(options::value(OPTION_CAMERA_DISTANCE) == 60, "70 steps down to 60");
    options::step(OPTION_FOG, 1);
    require(options::value(OPTION_FOG) == 200, "above the range moves to the limit");
    struct Range { uint32_t id; int low, high; };
    while (options::value(OPTION_FRAME_RATE) != int(RefreshRate::Manual)) options::step(OPTION_FRAME_RATE, 1);
    require(options::value(OPTION_FRAME_LIMIT) == 61, "saved rate");
    options::step(OPTION_FRAME_LIMIT, -1);
    require(options::value(OPTION_FRAME_LIMIT) == 60 && live.rr_manual_value == 60, "nearest lower rate, applied live");
    for (const Range range : {Range{OPTION_FRAME_LIMIT, 20, 240}, {OPTION_FOG, 0, 200}, {OPTION_CAMERA_DISTANCE, 20, 300},
            {OPTION_CAMERA_HEIGHT, 20, 300}, {OPTION_FIELD_OF_VIEW, -20, 60}, {OPTION_RACE_CARS, 2, 16}, {OPTION_MENU_STICK, 100, 250}})
        for (const int direction : {1, -1}) {
            int previous = options::value(range.id), moves = 0;
            for (; moves < 60; ++moves) {
                options::step(range.id, direction);
                const int now = options::value(range.id);
                if (now == previous) break;
                require((now > previous) == (direction > 0), "number direction");
                previous = now;
            }
            require(previous == (direction > 0 ? range.high : range.low), "limit of option " + std::to_string(range.id));
        }

    // Rows that would do nothing are unavailable, and a step leaves them alone.
    while (options::value(OPTION_RESOLUTION) != int(Resolution::Auto)) options::step(OPTION_RESOLUTION, 1);
    while (options::value(OPTION_FRAME_RATE) != int(RefreshRate::Display)) options::step(OPTION_FRAME_RATE, 1);
    while (options::value(OPTION_TRACK_DETAIL) != 0) options::step(OPTION_TRACK_DETAIL, 1);
    options::set_supported_antialiasing(0);
    for (const uint32_t id : {uint32_t(OPTION_SUPERSAMPLING), uint32_t(OPTION_FRAME_LIMIT), uint32_t(OPTION_DRAW_DISTANCE),
                              uint32_t(OPTION_ANTIALIASING), uint32_t(OPTION_COUNT)}) {
        const int before = options::value(id), count = applied;
        require(!options::available(id), "option " + std::to_string(id) + " should be unavailable");
        options::step(id, 1);
        require(options::value(id) == before && applied == count, "an unavailable row changed");
    }

    // The row stays usable without 2x, and a step skips the missing level.
    options::set_supported_antialiasing(1u << uint32_t(Antialiasing::MSAA4X));
    require(options::available(OPTION_ANTIALIASING), "4x without 2x is still a choice");
    while (options::value(OPTION_ANTIALIASING) != 0) options::step(OPTION_ANTIALIASING, 1);
    options::step(OPTION_ANTIALIASING, 1);
    require(options::value(OPTION_ANTIALIASING) == int(Antialiasing::MSAA4X), "step skips unsupported 2x");

    // The overlay holds the lock while it makes a row unavailable. A step that
    // was already waiting must see that, not the state from before it waited.
    options::step(OPTION_RESOLUTION, 1);
    require(options::available(OPTION_SUPERSAMPLING), "supersampling before the race");
    const int sampled = options::value(OPTION_SUPERSAMPLING);
    {
        std::unique_lock overlay(lambo::ui::frontend_mutex());
        std::thread game([] { options::step(OPTION_SUPERSAMPLING, 1); });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        auto graphics = port::current_graphics();
        graphics.res_option = Resolution::Auto;
        port::apply_graphics(graphics);
        overlay.unlock();
        game.join();
    }
    require(options::value(OPTION_SUPERSAMPLING) == sampled, "a waiting step changed an unavailable row");

    // Guest ABI: negative values are sign-extended and a1 is signed.
    port::set_camera_fov_add(-20);
    recomp_context ctx{};
    ctx.r4 = OPTION_FIELD_OF_VIEW;
    lambo_option_value(nullptr, &ctx);
    require(ctx.r2 == static_cast<gpr>(static_cast<int64_t>(-20)), "sign-extended value");
    lambo_option_available(nullptr, &ctx);
    require(ctx.r2 == 1, "available flag");
    ctx.r5 = 1;
    lambo_option_step(nullptr, &ctx);
    require(options::value(OPTION_FIELD_OF_VIEW) == -15, "guest step");
    ctx.r5 = static_cast<int32_t>(-1);
    lambo_option_step(nullptr, &ctx);
    require(options::value(OPTION_FIELD_OF_VIEW) == -20, "guest step back");
    ctx.r4 = OPTION_ARCADE_TIME_BONUS;
    ctx.r5 = 1;
    lambo_option_step(nullptr, &ctx);
    lambo_option_step(nullptr, &ctx);
    require(options::value(OPTION_ARCADE_TIME_BONUS) == 2, "guest Arcade time bonus step");

    port::flush_pending_graphics_updates();
    nlohmann::json saved;
    std::ifstream(path) >> saved;
    require(saved["camera_fov_add"] == -20.0 && saved["race_cars"] == 2 && saved["res_option"] == "Auto" &&
            saved["no_lod"] == false && saved["arcade_time_bonus"] == "easy", "changes were not saved");
    std::filesystem::remove_all(dir);
    std::cout << "PASS native option values\n";
}
