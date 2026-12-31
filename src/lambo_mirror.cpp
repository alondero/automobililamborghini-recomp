// Host side of the rear-view mirror. guest/mirror_view.c draws the road behind the car as
// one more view; this file gives that view its place, tells RT64 that it is reversed, and
// draws the frame. docs/rear-view-mirror.md
#include "lambo_mirror.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <utility>

#include "../guest/mirror_shape.h"
#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_hud_style.h"
#include "lambo_log.h"
#include "lambo_rain.h"
#include "lambo_race_field.h"
#include "lambo_race_snapshot.h"
#include "lambo_sky_panorama.h"
#include "lambo_vehicle.h"
#include "lambo_wdc_track.h"
#include "rt64_extended_gbi.h"

extern "C" void lambo_camera_begin_mirror(float vertical_fov, float aspect);
extern "C" void lambo_camera_end_mirror(void);

namespace lambo::mirror {
namespace {

bool seen = false;                          // in this frame
std::atomic<float> lower_edge{0};           // of the last frame's mirror, for the native display

std::int32_t& word(std::uint8_t* rdram, std::uint32_t a) { return MEM_W(0, static_cast<gpr>(static_cast<std::int32_t>(a))); }
std::int16_t& half(std::uint8_t* rdram, std::uint32_t a) { return MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(a))); }

// The mirror's own memory for each of the game's two graphics tasks: two viewports, two
// matrices, the frame's vertices and two display lists.
constexpr std::uint32_t kPieces = kFramePieces, kVertices = kPieces * 4;
constexpr std::uint32_t kGlassView = 0, kFullView = 16, kProjection = 64, kModel = 128, kFirstVertex = 192;
constexpr std::uint32_t kLists = kFirstVertex + kVertices * 16, kListBytes = 0x1000, kBytes = kLists + 2 * kListBytes;
constexpr float kUnits = 12.8f;               // vertex units for each pixel: 4096 across the view
// Never paired with the main camera between two frames.
constexpr std::uint32_t kViewGroup = 0x1F000001u;

struct Memory { std::uint32_t address = 0; Glass shape{}; };
std::array<Memory, 2> memories;
Memory* open = nullptr;                     // of the view that is being built

Memory* memory(std::uint8_t* rdram) {
    const int slot = lambo::rain::task_slot(rdram);
    if (slot < 0) return nullptr;
    Memory& own = memories[std::size_t(slot)];
    if (!own.address) own.address = lambo::rain::task_storage(rdram, kBytes);
    return own.address ? &own : nullptr;
}

struct List {
    std::uint8_t* rdram;
    std::uint32_t start, at;
    List(std::uint8_t* ram, std::uint32_t address) : rdram(ram), start(address), at(address) {}
    void command(std::uint32_t a, std::uint32_t b = 0) {
        word(rdram, at) = std::int32_t(a);
        word(rdram, at + 4) = std::int32_t(b);
        at += 8;
    }
    void extended(const GfxCommand* commands, int count) {
        for (int i = 0; i < count; ++i) command(commands[i].values.word0, commands[i].values.word1);
    }
    void extension(std::uint32_t code) { command((RT64_EXTENDED_OPCODE << 24) | code); }
    void viewport(std::uint32_t address) {
        GfxCommand c[2]{};
        gEXViewport(c, G_EX_ORIGIN_NONE, address);
        extended(c, 2);
    }
    void clip(int left, int top, int right, int bottom) {
        GfxCommand c[2]{};
        gEXSetScissor(c, 0, G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, left, top, right, bottom);
        extended(c, 2);
    }
    void run() {
        command(0xB8000000u);
        if (!lambo::rain::append_list(rdram, start)) LAMBO_LOG_WARN("mirror", "no room for the mirror's lists\n");
    }
};

void store_viewport(std::uint8_t* rdram, std::uint32_t at, float left, float top, float width, float height) {
    const std::array<float, 8> values{width * 2, height * 2, 511, 0, (left + width / 2) * 4, (top + height / 2) * 4, 511, 0};
    for (std::uint32_t i = 0; i < 8; ++i) half(rdram, at + i * 2) = std::int16_t(values[i]);
}

void store_scale(std::uint8_t* rdram, std::uint32_t at, float scale) {
    for (std::uint32_t i = 0; i < 16; ++i) {
        const auto fixed = std::int32_t((i == 15 ? 1.0f : i % 5 == 0 ? scale : 0.0f) * 65536.0f);
        half(rdram, at + i * 2) = std::int16_t(fixed >> 16);
        half(rdram, at + 32 + i * 2) = std::int16_t(fixed & 0xFFFF);
    }
}

// Everything that stays the same while the mirror stays in its place.
void store_shape(std::uint8_t* rdram, std::uint32_t address, const Glass& glass) {
    store_viewport(rdram, address + kGlassView, float(glass.left), float(glass.top), float(glass.width), float(glass.height));
    store_viewport(rdram, address + kFullView, 0, 0, 320, 240);
    store_scale(rdram, address + kProjection, 1.0f / 2048);
    store_scale(rdram, address + kModel, 1.0f);
    std::uint32_t at = address + kFirstVertex;
    for (const Corner& corner : frame_mesh(glass)) {
        const auto x = std::int16_t(std::lround((corner.x - 160) * kUnits));
        const auto y = std::int16_t(std::lround((120 - corner.y) * kUnits * 320 / 240));
        word(rdram, at) = std::int32_t(std::uint32_t(std::uint16_t(x)) << 16 | std::uint16_t(y));
        word(rdram, at + 4) = 0;
        word(rdram, at + 8) = 0;
        word(rdram, at + 12) = std::int32_t(corner.rgba);
        at += 16;
    }
}

Glass glass_now(std::uint8_t* rdram) {
    return place(lambo::hud::style() == HUD_STYLE_ORIGINAL, half(rdram, LAMBO_GUEST_RACE_MODE_ADDR) == lambo::race::Arcade);
}

constexpr std::array<std::uint32_t, 6> kPush{G_EX_PUSHOTHERMODE_V1, G_EX_PUSHCOMBINE_V1, G_EX_PUSHPRIMCOLOR_V1,
    G_EX_PUSHGEOMETRYMODE_V1, G_EX_PUSHSCISSOR_V1, G_EX_PUSHVIEWPORT_V1};
constexpr std::array<std::uint32_t, 6> kPop{G_EX_POPVIEWPORT_V1, G_EX_POPSCISSOR_V1, G_EX_POPGEOMETRYMODE_V1,
    G_EX_POPPRIMCOLOR_V1, G_EX_POPCOMBINE_V1, G_EX_POPOTHERMODE_V1};

// Where the game counts what a frame has used, with the names of guest/guest_globals.h
// (tests/test_guest_globals.py compares them). The first three are signed halfwords, the
// others are addresses in a word, all in the byte order that MEM_H and MEM_W read. The game
// thread owns them while it builds a race frame, and they grow with each command of the
// guest, so a value holds only for the guest call that asks. Only a log line uses them: a
// wrong value cannot change a frame. The guest's own check is is_mirror_full(). To replace
// them, let the guest pass its counts with the call.
constexpr std::uint32_t kTask = 0x8008C184u;        // task_index, 0 or 1
constexpr std::uint32_t kNextMatrix = 0x800986B8u;  // matrix_index, on from 512 in task 1
constexpr std::uint32_t kNextLight = 0x800A2FBAu;   // light_count, on from 32 in task 1
constexpr std::uint32_t kListEnd = 0x800A39CCu;     // display_list_cursor
constexpr std::uint32_t kTaskStart = 0x800A2BFCu;   // task_matrices, with the list behind them

// What a frame has used of the memory that all of its views and the 2D layer share.
struct Use { int matrices, lights, words; };
Use use(std::uint8_t* rdram) {
    const int task = half(rdram, kTask);
    const std::uint32_t list = std::uint32_t(word(rdram, kTaskStart)) + FRAME_LIST_START;
    return {half(rdram, kNextMatrix) - task * FRAME_MATRICES, half(rdram, kNextLight) - task * FRAME_LIGHTS,
            int(std::uint32_t(word(rdram, kListEnd)) - list) / 4};
}
Use before{};

// RT64 is the renderer that takes them, and without it there is no aspect ratio.
bool renderer_takes_extended_commands() { return lambo_sky_target_aspect() > 0; }

} // namespace
} // namespace lambo::mirror

namespace lambo::mirror {
bool drawing() { return open != nullptr; }
float shown_bottom() { return lower_edge.load(std::memory_order_relaxed); }
} // namespace lambo::mirror

using namespace lambo::mirror;

extern "C" void lambo_mirror_frame(void) {
    if (!seen) lower_edge.store(0, std::memory_order_relaxed);
    seen = false;
}

extern "C" void lambo_mirror_begin(std::uint8_t* rdram) {
    Memory* own = memory(rdram);
    if (!own) return;
    before = use(rdram);
    const Glass glass = glass_now(rdram);
    if (own->shape != glass) {
        store_shape(rdram, own->address, glass);
        own->shape = glass;
    }
    const int right = glass.left + glass.width, bottom = glass.top + glass.height;
    List list(rdram, own->address + kLists);
    list.command(0xE7000000u);
    for (const std::uint32_t code : kPush) list.extension(code);
    list.clip(glass.left, glass.top, right, bottom);
    // The far end of the depth buffer, in the glass only. The sky then covers the black.
    list.command(0xBA000020u, 0x000000F0u);
    list.command(0xB9000020u, 0x0F0A4024u);   // opaque, writes the depth of the next command
    list.command(0xEE000000u, 0x7FFF0000u);
    list.command(0xFCFFFFFFu, 0xFFFDF6FBu);
    list.command(0xFA000000u, 0x000000FFu);
    list.command(0xF6000000u | std::uint32_t(right * 4) << 12 | std::uint32_t(bottom * 4),
                 std::uint32_t(glass.left * 4) << 12 | std::uint32_t(glass.top * 4));
    list.command(0xE7000000u);
    list.command(0xEE000000u, 0);
    list.viewport(own->address + kGlassView);
    GfxCommand group[2]{};
    // As RT64 treats the main view. Blending the turn apart from the movement puts the eye
    // below the road, because the world's origin is far away.
    gEXMatrixGroup(group, kViewGroup, G_EX_INTERPOLATE_SIMPLE, G_EX_PUSH, 1,
                   G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE,
                   G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_INTERPOLATE, G_EX_COMPONENT_SKIP,
                   G_EX_COMPONENT_AUTO, G_EX_ORDER_AUTO, G_EX_EDIT_NONE,
                   G_EX_ASPECT_AUTO, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_AUTO);
    gEXSetMatrixGroupMirroredInset(group);
    list.extended(group, 2);
    list.run();
    lambo_camera_begin_mirror(MIRROR_FIELD_OF_VIEW, float(MIRROR_WIDTH) / MIRROR_HEIGHT);
    open = own;
    seen = true;
    lower_edge.store(bottom_share(glass), std::memory_order_relaxed);
}

extern "C" void lambo_mirror_end(std::uint8_t* rdram) {
    // The same memory as at the beginning, so that what was pushed there is always popped.
    const Memory* own = std::exchange(open, nullptr);
    if (!own) return;
    lambo_camera_end_mirror();
    lambo::wdc::billboard_viewport(rdram, false);
    static Use peak{};
    const Use after = use(rdram);
    if (after.matrices > peak.matrices || after.lights > peak.lights || after.words > peak.words) {
        peak = {std::max(peak.matrices, after.matrices), std::max(peak.lights, after.lights), std::max(peak.words, after.words)};
        LAMBO_LOG("mirror", "peak matrices=%d of %d lights=%d of %d words=%d of %d, before the mirror %d, %d and %d\n",
                  peak.matrices, FRAME_MATRICES, peak.lights, FRAME_LIGHTS, peak.words, FRAME_LIST_WORDS,
                  before.matrices, before.lights, before.words);
    }
    List list(rdram, own->address + kLists + kListBytes);
    GfxCommand pop{};
    gEXPopMatrixGroup(&pop, 1);
    list.command(0xE7000000u);
    list.extended(&pop, 1);
    list.extension(G_EX_PUSHPROJMATRIX_V1);
    list.clip(0, 0, 320, 240);
    list.viewport(own->address + kFullView);
    list.command(0x01030040u, own->address + kProjection);
    list.command(0x01060040u, own->address + kModel);
    list.command(0xBA000020u, 0x000000F0u);   // one cycle, no dither
    list.command(0xB9000020u, 0x00504240u);   // see-through, no depth
    list.command(0xFCFFFFFFu, 0xFFFE793Cu);   // colour and opacity of the vertices
    list.command(0xB6000000u, 0xFFFFFFFFu);
    list.command(0xB7000000u, 0x00000204u);
    // Fifteen pieces for each load, above the 32 vertices that the game's own lists use.
    constexpr std::uint32_t kLoad = 15, kSlot = 32;
    for (std::uint32_t first = 0; first < kPieces; first += kLoad) {
        const std::uint32_t pieces = std::min(kLoad, kPieces - first), vertices = pieces * 4;
        list.command(0x04000000u | (kSlot << 17) | (vertices << 10) | (vertices * 16 - 1), own->address + kFirstVertex + first * 64);
        for (std::uint32_t i = 0; i < pieces; ++i) {
            const std::uint32_t a = kSlot + i * 4;
            list.command(0xB1000000u | a << 17 | (a + 1) << 9 | (a + 2) << 1, a << 17 | (a + 2) << 9 | (a + 3) << 1);
        }
    }
    list.command(0xBD000000u);                // the model matrix
    list.command(0xE7000000u);
    list.extension(G_EX_POPPROJMATRIX_V1);
    for (const std::uint32_t code : kPop) list.extension(code);
    list.run();
}

// Asked once a frame, before the guest's own conditions. The mirror also needs memory for
// its lists.
extern "C" void lambo_mirror_shown(std::uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = lambo::config::choice(lambo::config::Choice::RearViewMirror) == 1 && renderer_takes_extended_commands() &&
        memory(rdram) != nullptr;
}
