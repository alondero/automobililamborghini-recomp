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
#include "hle/rt64_rigid_body.h"
#include "rt64_extended_gbi.h"

namespace {
constexpr std::uint32_t kStorage = 0x80400000u;
std::vector<std::uint8_t> memory(0x500000);
int setting = 0;
float target = 16.0f / 9.0f;
bool room = true, camera_set = false;
int task = 0;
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
int task_slot(std::uint8_t*) { return task; }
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
std::uint32_t view_group = 0;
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
        case G_EX_MATRIXGROUP_V1: group = true; at += 8; view_group = word(at); mirrored = (view_group >> 26) & 1; break;
        case G_EX_POPMATRIXGROUP_V1: group = false; break;
        case G_EX_SETVIEWPORT_V1: case G_EX_SETSCISSOR_V1: at += 8; break;
        default: break;
        }
    }
    require(false, "a list has no end");
}

// The view of a car on a bumpy road: its place, and how far down it looks.
constexpr float kEye[3] = {126.0f, 19.0f, -501.0f};
hlslpp::float4x4 view_from(float pitch) {
    const float c = std::cos(pitch), s = std::sin(pitch);
    hlslpp::float4x4 view = hlslpp::float4x4::identity();
    view[1][1] = c;
    view[1][2] = s;
    view[2][1] = -s;
    view[2][2] = c;
    view[3][0] = -kEye[0];
    view[3][1] = -(kEye[1] * c - kEye[2] * s);
    view[3][2] = -(kEye[1] * s + kEye[2] * c);
    return view;
}

// RT64 makes frames between those of the game, the way the view's group asks for. The
// glass is one unit above the road, far from the origin of the world: a turn that is
// blended without its movement puts the eye below the road.
void frames_between() {
    const auto part = [](int shift) { return std::uint8_t((view_group >> shift) & 3); };
    const float pitches[] = {0.0f, 0.02f, 0.0f, 0.02f, 0.01f, 0.03f};
    RT64::RigidBody body;
    for (std::size_t i = 1; i < std::size(pitches); ++i) {
        const hlslpp::float4x4 before = view_from(pitches[i - 1]), now = view_from(pitches[i]);
        body.updateLinear(before, now, part(3));
        body.updateAngular(before, now, part(5), part(7), part(9));
        body.updateDecomposition(now, (view_group >> 2) & 1);
        for (const float weight : {0.25f, 0.5f, 0.75f}) {
            const hlslpp::float4x4 eye = hlslpp::inverse(body.lerp(weight, before, now, true));
            const float height = eye[3][1];
            require(std::fabs(height - kEye[1]) < 0.1f, "a frame between two of the game moves the eye by " + std::to_string(height - kEye[1]));
        }
    }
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
    frames_between();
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
    // The lists of a view belong to the task that it began in, whatever the game says later.
    lambo_mirror_begin(memory.data());
    task = -1;
    lambo_mirror_end(memory.data());
    require(!drawing() && !camera_set && lists.size() == 4 && lists[2] == lists[0] && lists[3] == lists[1],
            "a view that began also ends, in its own memory");
    lambo_mirror_begin(memory.data());
    require(!drawing() && lists.size() == 4, "a task that is not the game's gets no mirror");
    std::cout << "rear-view mirror tests passed\n";
    return 0;
}
