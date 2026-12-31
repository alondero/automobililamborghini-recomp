// Draw the sky panorama in 3P/4P split screen. The frame dispatcher
// func_800030F8 calls the per-viewport sky emitter (vram 0x8000F6D8) only when
// the player count at 0x800CE6A4 is < 3. guest/game_flow.c passes that decision
// through here: returning 1 draws the sky the way 1P/2P do, so the game's own
// emitter runs. The native replacement draws the panorama as a ring around the
// camera and turns it with the camera's own view matrix.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>

#include "lambo_config.h"
#include "lambo_mirror.h"
#include "lambo_sky_panorama.h"
#include "lambo_track.h"
#include "lambo_rain.h"
#include "lambo_wdc_track.h"
#include "lambo_night.h"
#include "lambo_sky_art.h"
#include "lambo_weather.h"
#include "librecomp/addresses.hpp"
#include "recomp.h"
#include "rt64_extended_gbi.h"

#define LAMBO_DL_CURSOR 0x800A39CCu

// USA frame builder 0x80000FDC..0x80001028: two 0x7A50-byte task slots,
// task pointer at slot + 0x68, display list at task + 0x1C0. The list ends
// before the scheduler fields at slot + 0x7A28 (initialised at 0x80000840).
static constexpr uint32_t kFirstTask = 0x800BF1D8u + 0x68u;
static constexpr uint32_t kTaskStride = 0x7A50u;

namespace {

bool s_backdrop_group_open;
uint32_t s_panorama_start;
bool s_ring_drawn; // the last sky was the ring, so the sun is on it

void emit_cmd(uint8_t* rdram, uint32_t w0, uint32_t w1) {
    const gpr cursor_address = (gpr)(int32_t)LAMBO_DL_CURSOR;
    const gpr cursor = MEM_W(0, cursor_address);
    MEM_W(0, cursor) = (int32_t)w0;
    MEM_W(4, cursor) = (int32_t)w1;
    MEM_W(0, cursor_address) = (int32_t)(cursor + 8);
}

void emit_group_commands(uint8_t* rdram, const GfxCommand* commands, int count) {
    for (int i = 0; i < count; ++i) {
        emit_cmd(rdram, commands[i].values.word0, commands[i].values.word1);
    }
}

struct SkyView {
    uint32_t matrix; // the flat panorama's own matrix, free for the replacement
    uint32_t view;   // the world view matrix of the same camera
};

// The emitter's last three commands before s_panorama_start push the sky's roll,
// multiply by its scroll and pitch, and call its render state. Both viewport paths
// load the world view matrix at task + 0xc0 + 64 * camera after the sky (0x80004ECC
// and 0x80005334); guest/race_camera.c has already written it.
std::optional<SkyView> find_view(uint8_t* rdram, uint32_t task) {
    const auto word = [&](uint32_t address) { return static_cast<uint32_t>(MEM_W(0, static_cast<gpr>(static_cast<int32_t>(address)))); };
    if (s_panorama_start < task + 0x1d8 || word(s_panorama_start - 16) != 0x01000040) return {};
    const uint32_t matrix = 0x80000000u | word(s_panorama_start - 12);
    if (matrix < 0x800a6738 || matrix >= 0x800b6738 || (matrix - 0x800a6738) % 64) return {};
    const int camera = MEM_H(0, static_cast<gpr>(static_cast<int32_t>(0x800a2dbeu)));
    if (camera < 0 || camera >= 4) return {};
    return SkyView{matrix, task + 0xc0 + camera * 64};
}

// One entry of an N64 matrix: whole parts first, then fractions.
int32_t read_fixed(uint8_t* rdram, uint32_t matrix, unsigned i) {
    const gpr at = static_cast<gpr>(static_cast<int32_t>(matrix + i * 2));
    return int32_t(MEM_H(0, at)) * 65536 + uint16_t(MEM_H(32, at));
}

// Turn the sky with the camera, without its position. The projection clips beyond
// 275 to 550 units; dividing brings the sky into that range and moves no sightline.
void load_rotation(uint8_t* rdram, const SkyView& sky) {
    for (unsigned i = 0; i < 16; ++i) {
        const int32_t fixed = i == 15 ? 65536 : i < 12 && i % 4 < 3 ? read_fixed(rdram, sky.view, i) / kSkyMatrixDivisor : 0;
        const gpr at = static_cast<gpr>(static_cast<int32_t>(sky.matrix + i * 2));
        MEM_H(0, at) = static_cast<int16_t>(fixed >> 16);
        MEM_H(32, at) = static_cast<int16_t>(fixed);
    }
    // Load instead of multiply: the view matrix includes the roll.
    MEM_W(0, static_cast<gpr>(static_cast<int32_t>(s_panorama_start - 16))) = 0x01020040;
}

// Replace the six original tiles with a list outside the N64's 8 MiB. Normal guest
// lists keep their segmented addresses after the call.
void call_list(uint8_t* rdram, uint32_t list) {
    MEM_W(0, static_cast<gpr>(static_cast<int32_t>(LAMBO_DL_CURSOR))) = static_cast<int32_t>(s_panorama_start);
    GfxCommand extended{};
    gEXSetRDRAMExtended(&extended, 1);
    emit_group_commands(rdram, &extended, 1);
    // F3D G_DL preserves bit 31, which RT64 needs for extended addresses.
    // gEXDisplayList stores only 28 address bits and would lose that marker.
    emit_cmd(rdram, 0x06000000u, list);
    gEXSetRDRAMExtended(&extended, 0);
    emit_group_commands(rdram, &extended, 1);
}

// Sine and cosine of every slice edge, as the ring point at height zero.
const std::array<SkyVector, kSkySlices + 1>& ring_edges() {
    static const auto edges = [] {
        std::array<SkyVector, kSkySlices + 1> out;
        for (int i = 0; i <= kSkySlices; ++i)
            out[i] = lambo_sky_ring((i % kSkySlices) * kSkyTileUnits / kSkySlicesPerTile, 0.0);
        return out;
    }();
    return edges;
}

} // namespace

extern "C" void lambo_sky_panorama_start(uint8_t* rdram) {
    s_ring_drawn = false;
    s_panorama_start = s_backdrop_group_open
        ? static_cast<uint32_t>(MEM_W(0, static_cast<gpr>(static_cast<int32_t>(LAMBO_DL_CURSOR)))) : 0;
}

// Called on the guest game thread at 0x8001025C, after the six original tiles
// and before the emitter restores texture perspective. All addresses below are
// USA guest addresses, accessed through the runtime's word-swapped MEM macros.
// Reuse storage by the game's graphics-task buffer (0x800A2BFC, u32 pointer)
// and viewport (0x800CE6A6, s16). Its task-buffer reuse fence also protects this
// sublist until RT64 has consumed it. Keeping data outside the original 31 KiB
// task arena avoids stealing space from track geometry, especially in 4P.
// Layout/evidence and the DP-completion fence are recorded in docs/sky-panorama.md.
extern "C" void lambo_sky_extend_panorama(uint8_t* rdram) {
    if (!s_backdrop_group_open) {
        return;
    }
    const float target_aspect = lambo_sky_target_aspect();
    if (!(target_aspect > 0.0f)) {
        return; // The diagnostic renderer has no extended-address sublists.
    }
    const auto word = [&](uint32_t address) -> int32_t& {
        return MEM_W(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    const auto half = [&](uint32_t address) -> int16_t& {
        return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    const int player = half(0x800CE6A6u);
    const int track = half(0x800CE794u);
    const uint32_t textures = word(LAMBO_GUEST_TRACK_HEADER_ADDR);
    if (player < 0 || player > 4 || track < 0 || track >= 6 ||
        textures < 0x80000000u || textures >= 0x80800000u - sizeof(LamboTrackHeader)) {
        return;
    }

    const uint32_t task = word(0x800A2BFCu);
    const uint32_t cursor_before = word(LAMBO_DL_CURSOR);
    // Reserve our three commands plus both original restoration commands.
    // Subtract from the verified end instead of adding to an untrusted cursor.
    if ((task != kFirstTask && task != kFirstTask + kTaskStride) ||
        (cursor_before & 7u) != 0 || cursor_before < task + 0x1C0u ||
        cursor_before > task + 0x79C0u - 40u ||
        (s_panorama_start & 7u) != 0 || s_panorama_start < task + 0x1C0u ||
        s_panorama_start > cursor_before) {
        return;
    }

    const auto sky = find_view(rdram, task);
    if (!sky) return;
    const lambo::weather::Now weather = lambo::weather::now(rdram);
    // A chosen evening, night or storm goes before the sky of an imported course.
    const bool own_sky = weather.chosen && weather.state != lambo::weather::State{};
    if (const uint32_t shell = own_sky ? 0 : lambo::wdc::active_sky(rdram)) {
        load_rotation(rdram, *sky);
        call_list(rdram, shell);
        return;
    }

    // Validate every texture before replacing any stock draws. A partial list
    // cannot provide continuous coverage.
    for (int tile = 0; tile < LAMBO_SKY_ROWS * LAMBO_SKY_TILES; ++tile) {
        const uint32_t image = word(textures + offsetof(LamboTrackHeader, sky_textures) + tile * 4);
        if (image < 0x80000000u || image > 0x80800000u - 4096u) return;
    }
    // The camera looks along -Z of its own space: the third column of the matrix.
    const SkyVector forward = lambo_sky_normal({-double(read_fixed(rdram, sky->view, 2)),
        -double(read_fixed(rdram, sky->view, 6)), -double(read_fixed(rdram, sky->view, 10))});
    if (forward == SkyVector{}) return;

    // One sky, or one that fades into the next. Night, evening and Modern clouds are the port's
    // own pictures, 32x32 RGBA32 tiles for their fine gradients; day and Retro clouds have the
    // original's layout.
    using lambo::weather::Sky;
    const lambo::weather::SkyMix mix = lambo::weather::sky(weather.state);
    const bool fine_clouds = lambo_rain_style(rdram) == 2;
    const auto is_fine = [&](Sky one) { return one == Sky::Night || one == Sky::Sunset || (one == Sky::Storm && fine_clouds); };
    const int share = int(std::lround(mix.share * 255));
    const bool two = share > 0;
    const auto quads = [&](Sky one) { return (LAMBO_SKY_ROWS * (is_fine(one) ? 4 : 1) + 2) * kSkySlices; };
    const int max_quads = quads(mix.below) + (two ? quads(mix.above) : 0);
    // Room for two fine skies: guest memory is never given back, so each kind cannot have its own.
    constexpr int kMostQuads = 2 * (LAMBO_SKY_ROWS * 4 + 2) * kSkySlices;
    constexpr uint32_t buffer_size = kMostQuads * (64 + 9 * 8) + 192;
    static std::map<std::pair<uint32_t, int>, uint32_t> buffers;
    auto& buffer = buffers[{task, player}];
    if (buffer == 0) {
        auto* allocation = static_cast<uint8_t*>(recomp::alloc(rdram, buffer_size));
        if (allocation == nullptr) {
            return; // Preserve the original sky if the extension cannot be allocated.
        }
        buffer = 0x80000000u + static_cast<uint32_t>(allocation - rdram);
    }
    const double half_angle = lambo_sky_half_angle(lambo_camera_sky_vertical_fov(rdram), target_aspect,
                                                   half(0x800CE6A4u) == 2);
    uint32_t vertex = buffer;
    const uint32_t list = buffer + max_quads * 64;
    uint32_t cursor = list;
    const auto command = [&](uint32_t w0, uint32_t w1) {
        word(cursor) = static_cast<int32_t>(w0);
        word(cursor + 4) = static_cast<int32_t>(w1);
        cursor += 8;
    };
    const bool smooth = lambo_rain_active(rdram) != 0 || is_fine(mix.below) || (two && is_fine(mix.above));
    GfxCommand state{};
    gEXPushOtherMode(&state);
    command(state.values.word0, state.values.word1);
    command(0xBA001301u, 0x00080000u); // Perspective-correct texture coordinates.
    if (smooth) command(0xBA000C02u, 0x00002000u); // Bilinear sampling.
    const auto& edges = ring_edges();
    const auto point = [&](int edge, double height) { return lambo_sky_normal({edges[edge][0], height, edges[edge][2]}); };
    uint32_t loaded_image = 0;
    const auto draw_sky = [&](Sky kind) {
        bool replaced_art = false; // drawn by the port, with its own texture coordinates
        const bool fine = is_fine(kind);
        const int divisions = fine ? 4 : 1;
        const int columns_per_tile = fine ? kSkySlicesPerTile : 1;
        const int image_rows = LAMBO_SKY_ROWS * divisions;
        // One texture's strips together, and a cap next to the row that it continues:
        // RT64 splits a draw call at every texture load, and interpolation pairs
        // same-texture calls quadratically (docs/performance.md, sky panorama).
        const int groups = kSkyTiles * columns_per_tile;
        const int group_slices = kSkySlices / groups;
        for (int group = 0; group < groups; ++group) {
            const int tile = group / columns_per_tile, subtile = group % columns_per_tile;
            for (int band = 0; band < image_rows + 2; ++band) {
                const bool top_cap = band == 0, bottom_cap = band == image_rows + 1;
                const int image_row = std::clamp(band - 1, 0, image_rows - 1);
                const int row = image_row / divisions;
                const uint16_t mirrored = static_cast<uint16_t>(half(0x80089054u + track * 4 + row * 2));
                // The two ROM vertex banks differ only in horizontal texture
                // orientation. Copy the middle quad, including colour and UVs.
                const uint32_t source = ((mirrored & (1u << tile)) ? 0x8011F5D0u : 0x8011F450u) + row * 192 + 64;
                const double row_top = half(source + 2), row_step = (half(source + 2 * 16 + 2) - row_top) / divisions;
                const double top = row_top + row_step * (image_row % divisions), bottom = top + row_step;
                uint32_t tile_image = 0;
                for (int slice = group * group_slices; slice < (group + 1) * group_slices; ++slice) {
                    const double edge_height = top_cap ? top : bottom;
                    const bool visible = top_cap || bottom_cap
                        ? lambo_sky_in_view({point(slice, edge_height), point(slice + 1, edge_height),
                                             {0.0, top_cap ? 1.0 : -1.0, 0.0}}, forward, half_angle)
                        : lambo_sky_in_view({point(slice, top), point(slice + 1, top), point(slice, bottom),
                                             point(slice + 1, bottom)}, forward, half_angle);
                    if (!visible) continue;
                    if (!tile_image) {
                        const uint32_t original_image = word(textures +
                            offsetof(LamboTrackHeader, sky_textures) + (row * LAMBO_SKY_TILES + tile) * 4);
                        tile_image = kind == Sky::Night ? lambo::night::sky_tile(rdram, group, image_row, track)
                            : kind == Sky::Sunset ? lambo::sky::sunset_tile(rdram, group, image_row, track, textures)
                            : kind == Sky::Storm && fine ? lambo_rain_cloud_tile(rdram, group, image_row)
                            : kind == Sky::Storm ? lambo_rain_sky(rdram, tile, row, original_image) : original_image;
                        if (!tile_image) return false;
                        replaced_art = tile_image != original_image;
                    }
                    for (int v = 0; v < 4; ++v) {
                        // The original's order: right top, left top, left bottom, right bottom.
                        const bool right = v == 0 || v == 3, upper = v < 2;
                        const bool apex = top_cap ? upper : bottom_cap && !upper;
                        // A cap repeats the edge of the artwork up to the point where the ring closes.
                        const bool art_upper = top_cap || (!bottom_cap && upper);
                        const int source_vertex = art_upper ? (right ? 0 : 1) : (right ? 3 : 2);
                        for (int offset = 0; offset < 16; offset += 4) {
                            word(vertex + v * 16 + offset) = word(source + source_vertex * 16 + offset);
                        }
                        const SkyVector& edge = edges[slice + (right ? 1 : 0)];
                        const double height = art_upper ? top : bottom;
                        half(vertex + v * 16) = apex ? 0 : static_cast<int16_t>(std::lround(edge[0] * kSkyVertexScale));
                        half(vertex + v * 16 + 2) = apex ? (top_cap ? kSkyApex : -kSkyApex)
                                                         : static_cast<int16_t>(std::lround(height * kSkyVertexScale));
                        half(vertex + v * 16 + 4) = apex ? 0 : static_cast<int16_t>(std::lround(edge[2] * kSkyVertexScale));
                        const double fraction = (slice % kSkySlicesPerTile + (apex ? 0.5 : right ? 1.0 : 0.0)) / kSkySlicesPerTile;
                        const double uv_left = half(source + (art_upper ? 1 : 2) * 16 + 8);
                        const double uv_right = half(source + (art_upper ? 0 : 3) * 16 + 8);
                        half(vertex + v * 16 + 8) = static_cast<int16_t>(std::lround(fine
                            ? (fraction * columns_per_tile - subtile) * 31 * 32
                            : uv_left + fraction * (uv_right - uv_left)));
                        if (replaced_art) half(vertex + v * 16 + 10) = art_upper ? 31 * 32 : 0;
                    }
                    // Both formats use 4 KiB of TMEM and the same triangles as the original
                    // emitter (0x8000FA48..0x8000FCDC), using vertex-cache slots 0..3.
                    if (tile_image != loaded_image) {
                        command(fine ? 0xFD180000u : 0xFD100000u, tile_image);
                        command(fine ? 0xF5180000u : 0xF5100000u, fine ? 0x07094050u : 0x07094060u);
                        command(0xE6000000u, 0);
                        command(0xF3000000u, fine ? 0x073FF080u : 0x077FF080u);
                        command(0xE7000000u, 0);
                        command(fine ? 0xF5181000u : 0xF5102000u, fine ? 0x00094050u : 0x00094060u);
                        command(0xF2000000u, fine ? 0x0007C07Cu : 0x000FC07Cu);
                        loaded_image = tile_image;
                    }
                    command(0x0400103Fu, vertex);
                    command(0xB1000204u, 0x00040600u);
                    vertex += 64;
                }
            }
        }
        return true;
    };
    if (!draw_sky(mix.below)) return;
    if (two) {
        GfxCommand save[2]{};
        gEXPushCombineMode(&save[0]);
        gEXPushPrimColor(&save[1]);
        for (const GfxCommand& one : save) command(one.values.word0, one.values.word1);
        command(0xE7000000u, 0);
        // The original's colour, with alpha from the primitive colour instead of the vertex,
        // blended over the sky below.
        command(0xFCFFFFFFu, 0xFFFCF63Bu);
        command(0xFA000000u, 0xFFFFFF00u | uint32_t(share));
        command(0xB900031Du, 0x00504240u);
        if (!draw_sky(mix.above)) return;
        command(0xE7000000u, 0);
        gEXPopPrimColor(&save[0]);
        gEXPopCombineMode(&save[1]);
        for (const GfxCommand& one : save) command(one.values.word0, one.values.word1);
    }
    gEXPopOtherMode(&state);
    command(state.values.word0, state.values.word1);
    command(0xB8000000u, 0);

    load_rotation(rdram, *sky);
    call_list(rdram, list);
    s_ring_drawn = true;
}

// Where the sun of the ring is in the finished picture, 320 by 240 whatever the
// window's shape, in the units of guest/sun_flare.c: a line from the sun through the
// middle of the view, with the sun 1.5 lengths from the middle. Part 0 is its length
// across and part 1 the sky pitch that gives its length down. One-player views only,
// after the world, on the game thread; it reads the view matrix that the sky used.
// `authored` stands for every other sky, and for a task pointer that is not one of the
// game's two buffers.
// Guest reads, all big-endian through MEM_H and MEM_W, listed with their evidence in
// docs/sky-panorama.md, "Guest bridge and lifetime":
// - 0x800A2FB8, s16, heading of the sun in whole degrees. The race setup stores it for the
//   circuit before the first view is drawn, and it stays for the race. Any value is safe:
//   it only goes through a sine and a cosine. sun_heading in guest/guest_globals.h.
// - 0x800CE6A4, s16, player count. 0x800A2BFC, u32, current graphics-task buffer, whose
//   view matrix at +0xC0 is s15.16.
// To be replaced by arguments from guest/sun_flare.c, which can read the same fields.
extern "C" float lambo_sky_sun_line(uint8_t* rdram, int part, float authored) {
    const auto half = [&](uint32_t address) { return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address))); };
    if (!s_ring_drawn || half(0x800CE6A4u) > 1) return authored;
    const uint32_t task = static_cast<uint32_t>(MEM_W(0, static_cast<gpr>(static_cast<int32_t>(0x800A2BFCu))));
    if (task != kFirstTask && task != kFirstTask + kTaskStride) return authored;
    const double heading = half(0x800A2FB8u) * kSkyPi / 180.0;
    const SkyVector sun{kSkyRadius * std::sin(heading), kSkySunHeight * lambo::weather::sun_height(lambo::weather::now(rdram).state), kSkyRadius * std::cos(heading)};
    SkyVector seen{};
    for (unsigned axis = 0; axis < 3; ++axis)
        for (unsigned i = 0; i < 3; ++i) seen[axis] += sun[i] * read_fixed(rdram, task + 0xc0, i * 4 + axis) / 65536.0;
    const double height = std::tan(lambo_camera_sky_vertical_fov(rdram) * kSkyPi / 360.0);
    const double aspect = lambo_sky_target_aspect();
    if (!(height > 0.0) || !(aspect > 0.0)) return authored;
    // Behind the camera, or almost: far outside the view.
    if (seen[2] > -1.0) return part == 0 ? 1000.0f : authored;
    const double x = 160.0 * seen[0] / (-seen[2] * height * aspect), y = 120.0 - 120.0 * seen[1] / (-seen[2] * height);
    return static_cast<float>(part == 0 ? std::clamp(-x / 1.5, -1000.0, 1000.0)
                                        : std::clamp((97.0 - y) / 1.5 - 28.0, -1000.0, 1000.0));
}

extern "C" uint32_t lambo_sky_match_1p_guard(uint8_t* rdram, uint32_t at) {
    (void)rdram;
    return lambo::config::widescreen_sky_match() ? 1u : at;
}

// Bracket the game's own finite panorama with a semantic RT64 transform-group
// marker. This is deliberately explicit: the old renderer heuristic inferred a
// backdrop from a zero-translation view matrix, which could not distinguish the
// sky from every other rotation-only camera and had no knowledge of camera FOV.
extern "C" void lambo_sky_backdrop_begin(uint8_t* rdram) {
    if (s_backdrop_group_open) {
        return;
    }

    GfxCommand enable{};
    gEXEnable(&enable);
    emit_group_commands(rdram, &enable, 1);

    // The mirror's sky needs the same place and shape as its road, not the whole window's.
    const bool mirror = lambo::mirror::drawing();
    GfxCommand group[2]{};
    gEXMatrixGroup(group, G_EX_ID_AUTO, G_EX_INTERPOLATE_DECOMPOSE, G_EX_PUSH, 1,
                   G_EX_COMPONENT_AUTO, G_EX_COMPONENT_AUTO, G_EX_COMPONENT_AUTO,
                   G_EX_COMPONENT_AUTO, G_EX_COMPONENT_AUTO, G_EX_COMPONENT_SKIP,
                   G_EX_COMPONENT_AUTO, G_EX_ORDER_AUTO, G_EX_EDIT_NONE,
                   mirror ? G_EX_ASPECT_AUTO : G_EX_ASPECT_BACKDROP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_AUTO);
    if (mirror) gEXSetMatrixGroupMirroredInset(group);
    emit_group_commands(rdram, group, 2);
    s_backdrop_group_open = true;
    s_panorama_start = 0;
}

extern "C" void lambo_sky_backdrop_end(uint8_t* rdram) {
    if (!s_backdrop_group_open) {
        lambo::wdc::billboard_viewport(rdram, true);
        return; // first call's post-jal hook is also a branch merge label
    }

    GfxCommand pop{};
    gEXPopMatrixGroup(&pop, 1);
    emit_group_commands(rdram, &pop, 1);
    s_backdrop_group_open = false;
    lambo::wdc::billboard_viewport(rdram, true);
}
