// The rear-view mirror's host side: its place, the shape of its frame, and the commands
// around the guest's view. What a race looks like with it is
// scenarios/rear-view-mirror.json; that it changes no race is in test_game_flow_parity.cpp.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../guest/mirror_shape.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_hud_style.h"
#include "lambo_mirror.h"
#include "lambo_vehicle.h"
#include "rt64_extended_gbi.h"

namespace {
constexpr std::uint32_t kStorage = 0x80400000u;
std::vector<std::uint8_t> memory(0x500000);
int setting = 0;
float target = 16.0f / 9.0f;
bool room = true, camera_set = false;
std::vector<std::uint32_t> lists;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "FAIL " << message << '\n';
    std::exit(1);
}
std::uint32_t word(std::uint32_t at) { return std::uint32_t(*reinterpret_cast<std::int32_t*>(memory.data() + (at & 0x1FFFFFFF))); }
} // namespace

namespace lambo::config { int choice(Choice which) { return which == Choice::RearViewMirror ? setting : 0; } }
namespace lambo::rain {
int task_slot(std::uint8_t*) { return 0; }
std::uint32_t task_storage(std::uint8_t*, std::uint32_t bytes) {
    require(bytes < 0x10000, "the mirror's own memory stays small");
    return room ? kStorage : 0;
}
bool append_list(std::uint8_t*, std::uint32_t list) { lists.push_back(list); return true; }
}
namespace lambo::wdc { void billboard_viewport(std::uint8_t*, bool) {} }
extern "C" float lambo_sky_target_aspect(void) { return target; }
extern "C" void lambo_camera_begin_mirror(float fov, float aspect) {
    require(fov == MIRROR_FIELD_OF_VIEW && aspect == float(MIRROR_WIDTH) / MIRROR_HEIGHT, "the view and its cone agree");
    camera_set = true;
}
extern "C" void lambo_camera_end_mirror(void) { camera_set = false; }

namespace {
using namespace lambo::mirror;

int shown() {
    recomp_context ctx{};
    lambo_mirror_shown(memory.data(), &ctx);
    return int(ctx.r2);
}

void frame_shape() {
    for (const bool original : {false, true}) for (const bool arcade : {false, true}) {
        const Glass glass = place(original, arcade);
        require(glass.left * 2 + glass.width == 320 && glass.width == MIRROR_WIDTH && glass.height == MIRROR_HEIGHT,
                "the mirror is in the middle, in the shape of its view");
        // The original's time ends at line 38, and its arcade countdown at line 50.
        require(glass.top >= (original ? arcade ? 53 : 41 : 5) && glass.top + glass.height < 100, "the mirror clears the time and the road");
        require(bottom_share(glass) * 240 > float(glass.top + glass.height), "the frame counts as part of the mirror");
        const auto mesh = frame_mesh(glass);
        require(mesh.size() == std::size_t(kFramePieces) * 4, "the frame fits its memory");
        bool square_corner = false;
        for (std::size_t i = 0; i < mesh.size(); i += 4) {
            float area = 0;
            for (std::size_t k = 0; k < 4; ++k) {
                const Corner &p = mesh[i + k], &q = mesh[i + (k + 1) % 4];
                require(p.x > 80 && p.x < 240 && p.y > 0 && p.y < 110, "the frame stays at its place");
                area += p.x * q.y - q.x * p.y;
            }
            require(std::fabs(area) > 0.001f, "no piece is empty");
        }
        // The body must cover the corners of the picture, which is a rectangle.
        for (std::size_t i = 4; i < mesh.size(); ++i)
            square_corner |= std::hypot(mesh[i].x - float(glass.left), mesh[i].y - float(glass.top)) < 1.6f && (mesh[i].rgba & 0xFF) == 0xFF;
        require(square_corner, "the frame reaches over the square corner of the glass");
    }
}

// Pushes and pops of one list; a mirror that leaks one changes the 2D layer after it.
void count(std::uint32_t at, int& depth, bool& group, bool& mirrored) {
    for (int guard = 0; guard < 4096; ++guard, at += 8) {
        const std::uint32_t a = word(at), b = word(at + 4), code = a & 0xFFFFFF;
        if (a >> 24 == 0xB8) return;
        if (a >> 24 == 0x04) require(b >= kStorage && (a & 0x3FF) + 1 == ((a >> 10) & 0x3F) * 16, "a vertex load names its own size");
        if (a >> 24 != RT64_EXTENDED_OPCODE) continue;
        switch (code) {
        case G_EX_PUSHOTHERMODE_V1: case G_EX_PUSHCOMBINE_V1: case G_EX_PUSHPRIMCOLOR_V1: case G_EX_PUSHGEOMETRYMODE_V1:
        case G_EX_PUSHSCISSOR_V1: case G_EX_PUSHVIEWPORT_V1: case G_EX_PUSHPROJMATRIX_V1: ++depth; break;
        case G_EX_POPOTHERMODE_V1: case G_EX_POPCOMBINE_V1: case G_EX_POPPRIMCOLOR_V1: case G_EX_POPGEOMETRYMODE_V1:
        case G_EX_POPSCISSOR_V1: case G_EX_POPVIEWPORT_V1: case G_EX_POPPROJMATRIX_V1: --depth; break;
        case G_EX_MATRIXGROUP_V1: group = true; at += 8; mirrored = (word(at) >> 26) & 1; break;
        case G_EX_POPMATRIXGROUP_V1: group = false; break;
        case G_EX_SETVIEWPORT_V1: case G_EX_SETSCISSOR_V1: at += 8; break;
        default: break;
        }
    }
    require(false, "a list has no end");
}
} // namespace

int main() {
    require(shown() == 0, "the mirror is off by default");
    setting = 1;
    require(shown() == 1, "the setting shows it");
    target = 0;
    require(shown() == 0, "a renderer without extended commands has no mirror");
    target = 4.0f / 3.0f;
    frame_shape();

    require(!drawing() && shown_bottom() == 0, "nothing is drawn yet");
    int depth = 0;
    bool group = false, mirrored = false;
    lambo_mirror_frame();
    lambo_mirror_begin(memory.data());
    require(drawing() && camera_set && lists.size() == 1, "the view begins");
    count(lists[0], depth, group, mirrored);
    require(depth == 6 && group && mirrored, "the view is marked as reversed, on saved state");
    lambo_mirror_end(memory.data());
    require(!drawing() && !camera_set && lists.size() == 2, "the view ends");
    count(lists[1], depth, group, mirrored);
    require(depth == 0 && !group, "the 2D layer gets its state back");
    require(shown_bottom() > 0, "the race display knows where the mirror is");
    lambo_mirror_frame();
    require(shown_bottom() > 0, "until a frame has none");
    lambo_mirror_frame();
    require(shown_bottom() == 0, "and then it moves back");
    lambo_mirror_end(memory.data());
    require(lists.size() == 2, "an end without a begin does nothing");
    std::cout << "rear-view mirror tests passed\n";
    return 0;
}
