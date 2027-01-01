// Host side of the guest race frame state machine's three calls: the request
// switch and the o32 registers used by the two value queries. The order in
// which the guest sends them is covered by tests/test_game_flow_parity.cpp.
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "recomp.h"
#include "../guest/flow_seam.h"

extern "C" void lambo_flow_seam(uint8_t*, recomp_context*);
extern "C" void lambo_flow_view_fov(uint8_t*, recomp_context*);
extern "C" void lambo_flow_sky_visible(uint8_t*, recomp_context*);

namespace {
std::vector<std::string> ran;
uint8_t* seen = nullptr;
uint32_t received = 0;
int received_view = -1;
uint32_t answer = 0;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}
} // namespace

namespace lambo::ticks { void picture(uint8_t* rdram) { seen = rdram; ran.push_back("lambo::ticks::picture"); } }
void lambo_viewer_task_begin(uint8_t* rdram) { seen = rdram; ran.push_back("lambo_viewer_task_begin"); }
extern "C" {
#define NATIVE(name) void name(uint8_t* rdram) { seen = rdram; ran.push_back(#name); }
NATIVE(lambo_course_view_begin)
NATIVE(lambo_course_views_end)
NATIVE(lambo_rt_probe_task_begin)
NATIVE(lambo_rain_frame)
NATIVE(lambo_rain_camera)
NATIVE(lambo_vfx_frame)
NATIVE(lambo_vfx_view)
NATIVE(lambo_ws_split_wide_begin)
NATIVE(lambo_sky_backdrop_begin)
NATIVE(lambo_sky_backdrop_end)
NATIVE(lambo_ws_quad_panel_bg_stretch)
NATIVE(lambo_ws_quad_panel_bg_reset)
NATIVE(lambo_field_restart)
NATIVE(lambo_mirror_begin)
NATIVE(lambo_mirror_end)
#undef NATIVE
void lambo_mirror_frame(void) { ran.push_back("lambo_mirror_frame"); }
void lambo_vfx_restart(void) { ran.push_back("lambo_vfx_restart"); }
unsigned int lambo_camera_fov_bits(unsigned int authored, uint8_t* rdram, int view) {
    received_view = view;
    seen = rdram;
    received = authored;
    return answer;
}
uint32_t lambo_sky_match_1p_guard(uint8_t* rdram, uint32_t authored) {
    seen = rdram;
    received = authored;
    return answer;
}
}

int main() {
    uint8_t memory[16]{};
    const std::vector<std::pair<int, std::vector<std::string>>> expected = {
        {FLOW_SEAM_TASK_BEGIN, {"lambo::ticks::picture", "lambo_rt_probe_task_begin", "lambo_rain_frame", "lambo_vfx_frame", "lambo_mirror_frame", "lambo_viewer_task_begin"}},
        {FLOW_SEAM_SPLIT_WIDE_BEGIN, {"lambo_ws_split_wide_begin"}},
        {FLOW_SEAM_SKY_BEGIN, {"lambo_course_view_begin", "lambo_sky_backdrop_begin"}},
        {FLOW_SEAM_SKY_END, {"lambo_sky_backdrop_end"}},
        {FLOW_SEAM_CAMERA_OVERLAY, {"lambo_vfx_view", "lambo_rain_camera"}},
        {FLOW_SEAM_PANEL_BEGIN, {"lambo_ws_quad_panel_bg_stretch"}},
        {FLOW_SEAM_PANEL_END, {"lambo_ws_quad_panel_bg_reset"}},
        {FLOW_SEAM_RACE_RESTART, {"lambo_field_restart", "lambo_vfx_restart"}},
        {FLOW_SEAM_MIRROR_BEGIN, {"lambo_mirror_begin"}},
        {FLOW_SEAM_MIRROR_END, {"lambo_mirror_end"}},
        {FLOW_SEAM_VIEWS_END, {"lambo_course_views_end"}},
    };
    require(expected.size() == FLOW_SEAM_COUNT, "a request has no expected native");
    for (const auto& [request, natives] : expected) {
        recomp_context ctx{};
        ctx.r4 = request;
        ran.clear();
        seen = nullptr;
        lambo_flow_seam(memory, &ctx);
        require(ran == natives && seen == memory, "a request ran the wrong native");
    }
    ran.clear();
    for (int request : {-1, static_cast<int>(FLOW_SEAM_COUNT), 0x7fffffff}) {
        recomp_context ctx{};
        ctx.r4 = request;
        lambo_flow_seam(memory, &ctx);
    }
    require(ran.empty(), "an unknown request ran a native");

    recomp_context view{};
    view.f12.u32l = 0x42340000u; // 45 degrees
    view.r5 = 2;
    answer = 0x425c0000u;        // 55 degrees
    lambo_flow_view_fov(memory, &view);
    require(received == 0x42340000u && received_view == 2 && view.f0.u32l == answer && view.f12.u32l == 0x42340000u,
            "the field-of-view query uses the wrong registers");

    for (uint32_t decision : {0u, 1u}) {
        recomp_context sky{};
        sky.r4 = 1u - decision;
        answer = decision;
        lambo_flow_sky_visible(memory, &sky);
        require(received == 1u - decision && sky.r2 == decision, "the sky query uses the wrong registers");
    }
    std::cout << "game-flow seam tests passed\n";
    return 0;
}
