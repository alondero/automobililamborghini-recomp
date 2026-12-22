// Host side of the guest race setup and race camera calls: the request switch
// and the o32 registers of the three value queries. The order in which the
// guest sends them is covered by the race setup and race camera parity tests.
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "recomp.h"
#include "../guest/race_seam.h"

extern "C" void lambo_race_seam(uint8_t*, recomp_context*);
extern "C" void lambo_race_camera_distance(uint8_t*, recomp_context*);
extern "C" void lambo_race_camera_height(uint8_t*, recomp_context*);
extern "C" void lambo_race_grid_slot(uint8_t*, recomp_context*);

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

extern "C" {
#define NATIVE(name) void name(uint8_t* rdram) { seen = rdram; ran.push_back(#name); }
NATIVE(lambo_field_prepare)
NATIVE(lambo_field_count)
NATIVE(lambo_field_grid_begin)
NATIVE(lambo_field_grid_end)
NATIVE(lambo_track_patch_on_track_loaded)
NATIVE(lambo_wdc_on_track_loaded)
NATIVE(lambo_rt_probe_sun_art)
#undef NATIVE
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
int lambo_field_start_record(uint8_t* rdram, int entrant, int authored) {
    seen = rdram;
    return entrant == 5 && authored == 13 ? 8 : -1;
}
}

int main() {
    uint8_t memory[16]{};
    const std::vector<std::pair<int, std::vector<std::string>>> expected = {
        {RACE_SEAM_SETUP_BEGIN, {"lambo_field_prepare"}},
        {RACE_SEAM_FIELD_COUNT, {"lambo_field_count"}},
        // Corrections must land before the rain cache drops the old track.
        {RACE_SEAM_TRACK_LOADED,
         {"lambo_track_patch_on_track_loaded", "lambo_wdc_on_track_loaded", "lambo_rain_invalidate"}},
        {RACE_SEAM_GRID_BEGIN, {"lambo_field_grid_begin"}},
        {RACE_SEAM_GRID_END, {"lambo_field_grid_end"}},
        {RACE_SEAM_CAMERA_DONE, {"lambo_rt_probe_sun_art"}},
    };
    require(expected.size() == RACE_SEAM_COUNT, "a request has no expected native");
    for (const auto& [request, natives] : expected) {
        recomp_context ctx{};
        ctx.r4 = request;
        ran.clear();
        seen = nullptr;
        lambo_race_seam(memory, &ctx);
        require(ran == natives && seen == memory, "a request ran the wrong natives");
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

    recomp_context grid{};
    grid.r4 = 5;
    grid.r5 = 13;
    lambo_race_grid_slot(memory, &grid);
    require(grid.r2 == 8 && grid.r4 == 5 && grid.r5 == 13, "the grid query uses the wrong registers");
    std::cout << "race seams passed\n";
    return 0;
}
