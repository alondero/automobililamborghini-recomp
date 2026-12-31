#include "lambo_native_options.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <mutex>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_setting_choices.h"
#include "lambo_weather.h"
#include "ui/lambo_frontend_input.h"

namespace lambo::native_options {
namespace {
namespace port = lambo::config;
using namespace lambo::choices;
using namespace ultramodern::renderer;

std::atomic<uint32_t> supported_antialiasing{0};
// Width in the high half, height in the low half. Zero until known: no limit.
std::atomic<uint32_t> display_size{0};

// Rates players ask for by name. A step from any other saved rate goes to the
// nearest entry in that direction. The overlay slider covers 20 to 240.
constexpr int kFrameLimits[] = {20, 30, 40, 50, 60, 75, 90, 100, 120, 144, 165, 180, 200, 240};

// Steps land on multiples, so a hand-edited 65 goes to 60 or 70. A saved value
// outside the row's range moves to the nearest limit.
int step_number(double current, int direction, int step, int low, int high) {
    const double steps = current / step;
    const double next = direction < 0 ? std::ceil(steps - 1e-6) - 1 : std::floor(steps + 1e-6) + 1;
    return int(std::clamp(next * step, double(low), double(high)));
}

int percent(double scale) { return int(std::lround(scale * 100.0)); }

int step_rate(int current, int direction) {
    if (direction < 0) {
        for (auto rate = std::rbegin(kFrameLimits); rate != std::rend(kFrameLimits); ++rate)
            if (*rate < current) return *rate;
        return *std::begin(kFrameLimits);
    }
    for (const int rate : kFrameLimits)
        if (rate > current) return rate;
    return *std::prev(std::end(kFrameLimits));
}

// Next choice, wrapping. `current` may be the unnamed CUSTOM entry at `count`:
// it leads back into the named list and is never offered again.
uint32_t wrap(uint32_t current, int direction, uint32_t count) {
    if (current >= count) return direction < 0 ? count - 1 : 0;
    return (current + (direction < 0 ? count - 1 : 1)) % count;
}

// The guest indexes its text by these enums' values.
static_assert(int(WindowMode::OptionCount) == WINDOW_MODE_CHOICES);
static_assert(int(HUDRatioMode::OptionCount) == HUD_POSITION_CHOICES);
static_assert(int(Resolution::OptionCount) == RESOLUTION_CHOICES);
static_assert(int(Antialiasing::OptionCount) == ANTIALIASING_CHOICES);
static_assert(int(RefreshRate::OptionCount) == FRAME_RATE_CHOICES);
static_assert(int(lambo::weather::Choice::Count) == WEATHER_CHOICES);

template <typename Enum>
Enum wrap(Enum current, int direction, Enum count) {
    return Enum(wrap(uint32_t(current), direction, uint32_t(count)));
}

bool has_window() {
#if defined(__ANDROID__)
    return false;
#else
    return true;
#endif
}

bool supports(Antialiasing level) {
    return level == Antialiasing::None ||
           (supported_antialiasing.load(std::memory_order_acquire) >> uint32_t(level) & 1);
}

bool fits_display(const WindowPreset& preset) {
    const uint32_t display = display_size.load(std::memory_order_acquire);
    return display == 0 || (preset.width <= int(display >> 16) && preset.height <= int(display & 0xffff));
}

template <typename Edit>
void edit_graphics(Edit edit) {
    auto graphics = port::current_graphics();
    edit(graphics);
    port::apply_graphics(graphics);
}

} // namespace

void set_supported_antialiasing(uint32_t mask) {
    supported_antialiasing.store(mask, std::memory_order_release);
}

void set_display_size(int width, int height) {
    if (width > 0 && height > 0 && width <= 0xffff && height <= 0xffff)
        display_size.store(uint32_t(width) << 16 | uint32_t(height), std::memory_order_release);
}

int32_t value(uint32_t option) {
    switch (option) {
    case OPTION_WINDOW_MODE: return int32_t(port::current_graphics().wm_option);
    case OPTION_WINDOW_SIZE: {
        const auto size = port::window_size();
        return int32_t(window_preset_from_size(size.width, size.height));
    }
    // Manual has no row text because nothing in the port writes it.
    case OPTION_ASPECT_RATIO: return port::current_graphics().ar_option != AspectRatio::Original;
    case OPTION_HUD_POSITION: return int32_t(port::current_graphics().hr_option);
    case OPTION_HDR: return port::hdr();
    case OPTION_RESOLUTION: return int32_t(port::current_graphics().res_option);
    case OPTION_SUPERSAMPLING: return std::clamp(port::current_graphics().ds_option, 1, 4) - 1;
    case OPTION_ANTIALIASING: return int32_t(port::current_graphics().msaa_option);
    case OPTION_FRAME_RATE: return int32_t(port::current_graphics().rr_option);
    case OPTION_FRAME_LIMIT: return port::current_graphics().rr_manual_value;
    case OPTION_TRACK_DETAIL: return int32_t(track_detail());
    case OPTION_DRAW_DISTANCE: return int32_t(draw_distance_choice());
    case OPTION_FOG: return percent(port::global_fog_scale());
    case OPTION_SPLIT_FOG: return port::widescreen_fog_match();
    case OPTION_SPLIT_SKY: return port::widescreen_sky_match();
    case OPTION_CAMERA_DISTANCE: return percent(port::camera_distance_scale());
    case OPTION_CAMERA_HEIGHT: return percent(port::camera_height_scale());
    case OPTION_FIELD_OF_VIEW: return int32_t(std::lround(port::camera_fov_add()));
    case OPTION_CAR_DETAILS: return port::car_select_info();
    case OPTION_BLUE_HUD_BAR: return !port::remove_blue_hud_bar();
    case OPTION_RACE_CARS: return port::race_cars();
    case OPTION_AUTO_PIT_STOPS: return port::automatic_pit_stops();
    case OPTION_SLIP_RUMBLE: return port::slip_rumble();
    case OPTION_MENU_STICK: return percent(port::menu_stick_sensitivity());
    case OPTION_TIRE_DISPLAY: return port::tire_display();
    case OPTION_ARCADE_TIME_BONUS: return int32_t(port::arcade_time_bonus());
    case OPTION_WEATHER: return port::choice(port::Choice::Weather);
    default: return 0;
    }
}

bool available(uint32_t option) {
    switch (option) {
    case OPTION_WINDOW_MODE:
    case OPTION_WINDOW_SIZE:
    case OPTION_HDR: return has_window();
    // Auto already renders at the window's size.
    case OPTION_SUPERSAMPLING: return port::current_graphics().res_option != Resolution::Auto;
    case OPTION_ANTIALIASING: return supported_antialiasing.load(std::memory_order_acquire) != 0;
    case OPTION_FRAME_LIMIT: return port::current_graphics().rr_option == RefreshRate::Manual;
    // The game keeps its own distances while track detail is Original.
    case OPTION_DRAW_DISTANCE: return port::no_lod();
    default: return option < OPTION_COUNT;
    }
}

void step(uint32_t option, int32_t direction) {
    if (direction == 0) return;
    // Setters and snapshot edits share this lock with the overlay and F11, so
    // two edits cannot lose each other. No overlay state is touched here: the
    // settings revision makes an open page read the new value.
    std::lock_guard lock(lambo::ui::frontend_mutex());
    // Under the lock: an edit that was ahead of this one can disable the row.
    if (!available(option)) return;
    switch (option) {
    case OPTION_WINDOW_MODE:
        edit_graphics([&](auto& g) { g.wm_option = wrap(g.wm_option, direction, WindowMode::OptionCount); });
        break;
    case OPTION_WINDOW_SIZE: {
        uint32_t choice = uint32_t(value(option));
        for (size_t tries = 0; tries < kWindowPresets.size(); ++tries) {
            choice = wrap(choice, direction, kWindowPresetCustom);
            if (!fits_display(kWindowPresets[choice])) continue;
            port::set_window_size({kWindowPresets[choice].width, kWindowPresets[choice].height});
            break;
        }
        break;
    }
    case OPTION_ASPECT_RATIO:
        edit_graphics([](auto& g) {
            g.ar_option = g.ar_option == AspectRatio::Original ? AspectRatio::Expand : AspectRatio::Original;
        });
        break;
    case OPTION_HUD_POSITION:
        edit_graphics([&](auto& g) { g.hr_option = wrap(g.hr_option, direction, HUDRatioMode::OptionCount); });
        break;
    case OPTION_HDR: port::set_hdr(!port::hdr()); break;
    case OPTION_RESOLUTION:
        edit_graphics([&](auto& g) { g.res_option = wrap(g.res_option, direction, Resolution::OptionCount); });
        break;
    case OPTION_SUPERSAMPLING:
        edit_graphics([&](auto& g) { g.ds_option = int(wrap(uint32_t(value(option)), direction, 4)) + 1; });
        break;
    case OPTION_ANTIALIASING:
        edit_graphics([&](auto& g) {
            do g.msaa_option = wrap(g.msaa_option, direction, Antialiasing::OptionCount);
            while (!supports(g.msaa_option));
        });
        break;
    case OPTION_FRAME_RATE:
        edit_graphics([&](auto& g) { g.rr_option = wrap(g.rr_option, direction, RefreshRate::OptionCount); });
        break;
    case OPTION_FRAME_LIMIT:
        edit_graphics([&](auto& g) { g.rr_manual_value = step_rate(g.rr_manual_value, direction); });
        break;
    case OPTION_TRACK_DETAIL:
        set_track_detail(wrap(track_detail(), direction, TrackDetail::Custom), {});
        break;
    case OPTION_DRAW_DISTANCE:
        set_draw_distance_choice(wrap(draw_distance_choice(), direction, kDrawDistanceCustom), 1.0);
        break;
    case OPTION_FOG:
        port::set_global_fog_scale(step_number(port::global_fog_scale() * 100, direction, 10, 0, 200) / 100.0);
        break;
    case OPTION_SPLIT_FOG: port::set_widescreen_fog_match(!port::widescreen_fog_match()); break;
    case OPTION_SPLIT_SKY: port::set_widescreen_sky_match(!port::widescreen_sky_match()); break;
    case OPTION_CAMERA_DISTANCE:
        port::set_camera_distance_scale(step_number(port::camera_distance_scale() * 100, direction, 10, 20, 300) / 100.0);
        break;
    case OPTION_CAMERA_HEIGHT:
        port::set_camera_height_scale(step_number(port::camera_height_scale() * 100, direction, 10, 20, 300) / 100.0);
        break;
    case OPTION_FIELD_OF_VIEW:
        port::set_camera_fov_add(step_number(port::camera_fov_add(), direction, 5, -20, 60));
        break;
    case OPTION_CAR_DETAILS: port::set_car_select_info(!port::car_select_info()); break;
    case OPTION_BLUE_HUD_BAR: port::set_remove_blue_hud_bar(!port::remove_blue_hud_bar()); break;
    case OPTION_RACE_CARS: port::set_race_cars(step_number(port::race_cars(), direction, 1, 2, 16)); break;
    case OPTION_AUTO_PIT_STOPS: port::set_automatic_pit_stops(!port::automatic_pit_stops()); break;
    case OPTION_SLIP_RUMBLE: port::set_slip_rumble(!port::slip_rumble()); break;
    case OPTION_MENU_STICK:
        port::set_menu_stick_sensitivity(step_number(port::menu_stick_sensitivity() * 100, direction, 10, 100, 250) / 100.0);
        break;
    case OPTION_TIRE_DISPLAY: port::set_tire_display(!port::tire_display()); break;
    case OPTION_ARCADE_TIME_BONUS:
        port::set_arcade_time_bonus(static_cast<port::ArcadeTimeBonus>(wrap(
            uint32_t(value(option)), direction, ARCADE_TIME_BONUS_CHOICES)));
        break;
    case OPTION_WEATHER:
        port::set_choice(port::Choice::Weather, int(wrap(uint32_t(value(option)), direction, WEATHER_CHOICES)));
        break;
    default: break;
    }
    LAMBO_LOG("options", "option %u = %d\n", unsigned(option), int(value(option)));
}

} // namespace lambo::native_options

// Guest ABI. Option id in a0, direction in a1. No guest memory crosses here.
// Word results are sign-extended, as o32 requires in 64-bit registers.
extern "C" void lambo_option_value(uint8_t*, recomp_context* ctx) {
    ctx->r2 = static_cast<gpr>(lambo::native_options::value(static_cast<uint32_t>(ctx->r4)));
}

extern "C" void lambo_option_available(uint8_t*, recomp_context* ctx) {
    ctx->r2 = lambo::native_options::available(static_cast<uint32_t>(ctx->r4));
}

extern "C" void lambo_option_step(uint8_t*, recomp_context* ctx) {
    lambo::native_options::step(static_cast<uint32_t>(ctx->r4), static_cast<int32_t>(ctx->r5));
}
