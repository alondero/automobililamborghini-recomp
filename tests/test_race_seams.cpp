// Host side of the guest race setup and race camera calls: the request switch
// and the o32 registers of the four value queries. The order in which the
// guest sends them is covered by the race setup and race camera parity tests.
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "recomp.h"
#include "../guest/race_seam.h"
#include "lambo_course.h"

extern "C" void lambo_race_seam(uint8_t*, recomp_context*);
extern "C" void lambo_race_camera_distance(uint8_t*, recomp_context*);
extern "C" void lambo_race_camera_height(uint8_t*, recomp_context*);
extern "C" void lambo_race_camera_view(uint8_t*, recomp_context*);
extern "C" void lambo_race_camera_orbit(uint8_t*, recomp_context*);
extern "C" void lambo_race_grid_slot(uint8_t*, recomp_context*);
extern "C" void lambo_race_roster(uint8_t*, recomp_context*);
extern "C" void lambo_is_sun_hidden(uint8_t*, recomp_context*);
extern "C" void lambo_get_sun_line(uint8_t*, recomp_context*);
extern "C" void lambo_get_map_percent(uint8_t*, recomp_context*);
extern "C" void lambo_get_digit_texture(uint8_t*, recomp_context*);

namespace {
std::vector<std::string> ran;
uint8_t* seen = nullptr;
uint32_t received = 0;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}
} // namespace

void lambo_viewer_race_setup() { ran.push_back("lambo_viewer_race_setup"); }
extern "C" {
#define NATIVE(name) void name(uint8_t* rdram) { seen = rdram; ran.push_back(#name); }
NATIVE(lambo_course_loaded)
NATIVE(lambo_field_prepare)
NATIVE(lambo_field_count)
NATIVE(lambo_field_grid_begin)
NATIVE(lambo_field_grid_end)
NATIVE(lambo_track_patch_on_track_loaded)
NATIVE(lambo_wdc_on_track_loaded)
NATIVE(lambo_rt_probe_sun_art)
NATIVE(lambo_sky_panorama_start)
NATIVE(lambo_sky_extend_panorama)
#undef NATIVE
void lambo_mod_scene_reset(uint8_t* rdram, recomp_context* ctx) {
    seen = ctx ? rdram : nullptr;
    ran.push_back("lambo_mod_scene_reset");
}
int sun_part = 0;
float lambo_sky_sun_line(uint8_t* rdram, int part, float authored) {
    seen = rdram;
    sun_part = part;
    return authored + 1;
}
int filled = 0;
int lambo_field_roster(uint8_t* rdram) {
    seen = rdram;
    return filled;
}
unsigned rain = 0;
unsigned lambo_rain_active(uint8_t* rdram) {
    seen = rdram;
    return rain;
}
uint32_t lambo_wdc_map_percent(uint8_t* rdram) {
    seen = rdram;
    return 85;
}
uint32_t lambo_field_digit_texture(uint8_t* rdram, int digit, uint32_t original) {
    seen = rdram;
    return digit == 7 ? original + 0x100 : 0;
}
void lambo_rain_invalidate(void) { ran.push_back("lambo_rain_invalidate"); }
unsigned int lambo_camera_scale_bits(unsigned int authored, uint8_t* rdram) {
    seen = rdram;
    received = authored;
    return 0x44480000u; // 800
}
unsigned int lambo_camera_height_bits(unsigned int authored, uint8_t* rdram) {
    seen = rdram;
    received = authored;
    return 0x43160000u; // 150
}
int lambo_camera_control_view(uint8_t* rdram, int channel, int authored) {
    seen = rdram;
    return channel == 3 && authored == 1 ? 2 : -1;
}
float lambo_camera_control_orbit(uint8_t* rdram, int channel, int part) {
    seen = rdram;
    return channel == 3 && part == 1 ? -12.5f : 0.0f;
}
int lambo_field_start_record(uint8_t* rdram, int entrant, int authored) {
    seen = rdram;
    return entrant == 5 && authored == 13 ? 8 : -1;
}
}

int main() {
    uint8_t memory[16]{};
    const std::vector<std::pair<int, std::vector<std::string>>> expected = {
        {RACE_SEAM_SETUP_BEGIN, {"lambo_viewer_race_setup", "lambo_field_prepare"}},
        {RACE_SEAM_FIELD_COUNT, {"lambo_field_count"}},
        // Corrections must land before the rain cache drops the old track.
        {RACE_SEAM_TRACK_LOADED,
         {"lambo_track_patch_on_track_loaded", "lambo_wdc_on_track_loaded", "lambo_course_loaded", "lambo_rain_invalidate"}},
        {RACE_SEAM_GRID_BEGIN, {"lambo_field_grid_begin"}},
        {RACE_SEAM_GRID_END, {"lambo_field_grid_end"}},
        {RACE_SEAM_CAMERA_DONE, {"lambo_rt_probe_sun_art"}},
        {RACE_SEAM_SCENE_RESET, {"lambo_mod_scene_reset"}},
        {7, {}}, {8, {}},      // retired: the flare bracket
        {RACE_SEAM_SKY_BEGIN, {"lambo_sky_panorama_start"}},
        {RACE_SEAM_SKY_END, {"lambo_sky_extend_panorama"}},
    };
    require(expected.size() == RACE_SEAM_COUNT, "a request has no expected native");
    for (const auto& [request, natives] : expected) {
        recomp_context ctx{};
        ctx.r4 = request;
        ran.clear();
        seen = nullptr;
        lambo_race_seam(memory, &ctx);
        require(ran == natives && (natives.empty() || seen == memory), "a request ran the wrong natives");
    }
    ran.clear();
    for (int request : {-1, static_cast<int>(RACE_SEAM_COUNT), 0x7fffffff}) {
        recomp_context ctx{};
        ctx.r4 = request;
        lambo_race_seam(memory, &ctx);
    }
    require(ran.empty(), "an unknown request ran a native");

    recomp_context view{};
    view.f12.u32l = 0x44610000u; // 900
    lambo_race_camera_distance(memory, &view);
    require(received == 0x44610000u && view.f0.u32l == 0x44480000u && view.f12.u32l == 0x44610000u,
            "the camera distance query uses the wrong registers");
    view.f12.u32l = 0x43960000u; // 300
    lambo_race_camera_height(memory, &view);
    require(received == 0x43960000u && view.f0.u32l == 0x43160000u,
            "the camera height query uses the wrong registers");

    recomp_context control{};
    control.r4 = 3;
    control.r5 = 1;
    seen = nullptr;
    lambo_race_camera_view(memory, &control);
    require(control.r2 == 2 && seen == memory, "the camera view query uses the wrong registers");
    lambo_race_camera_orbit(memory, &control);
    require(control.f0.fl == -12.5f && control.r4 == 3 && control.r5 == 1,
            "the camera orbit query uses the wrong registers");

    recomp_context grid{};
    grid.r4 = 5;
    grid.r5 = 13;
    lambo_race_grid_slot(memory, &grid);
    require(grid.r2 == 8 && grid.r4 == 5 && grid.r5 == 13, "the grid query uses the wrong registers");
    for (int value : {0, 1}) {
        recomp_context roster{};
        roster.r2 = 7;
        filled = value;
        seen = nullptr;
        lambo_race_roster(memory, &roster);
        require(roster.r2 == static_cast<gpr>(value) && seen == memory, "the roster query uses the wrong registers");
    }
    for (unsigned mode : {0u, 2u}) {
        recomp_context sun{};
        rain = mode;
        seen = nullptr;
        lambo_is_sun_hidden(memory, &sun);
        require(sun.r2 == (mode ? 1 : 0) && seen == memory, "the sun query uses the wrong registers");
    }
    recomp_context line{};
    line.r4 = 1;
    line.r5 = 0x40200000; // 2.5
    seen = nullptr;
    lambo_get_sun_line(memory, &line);
    require(line.f0.fl == 3.5f && sun_part == 1 && seen == memory, "the sun line query uses the wrong registers");
    lambo::course::mirrored = true;
    lambo_get_sun_line(memory, &line);
    require(line.f0.fl == 3.5f, "only the sun line across the picture turns in a mirrored race");
    line.r4 = 0;
    lambo_get_sun_line(memory, &line);
    require(line.f0.fl == -3.5f, "the sun line is not mirrored");
    lambo::course::mirrored = false;
    recomp_context map{};
    seen = nullptr;
    lambo_get_map_percent(memory, &map);
    require(map.r2 == 85 && seen == memory, "the map scale query uses the wrong registers");
    recomp_context digit{};
    digit.r4 = 7;
    digit.r5 = static_cast<gpr>(static_cast<int32_t>(0x8015a420u));
    lambo_get_digit_texture(memory, &digit);
    require(digit.r2 == static_cast<gpr>(static_cast<int32_t>(0x8015a520u)), "the digit query uses the wrong registers");
    std::cout << "race seams passed\n";
    return 0;
}
