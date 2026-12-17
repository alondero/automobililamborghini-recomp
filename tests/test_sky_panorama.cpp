#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include "recomp.h"
#include "lambo_sky_panorama.h"
#include "lambo_render_aspect.h"
#include "sky_reference.h"

extern "C" void lambo_sky_backdrop_begin(uint8_t*);
extern "C" void lambo_sky_backdrop_end(uint8_t*);
static float sky_fov = 100.0f;
static float sky_aspect = 32.0f / 9.0f;
static bool night_sky;
static bool storm_sky;
extern "C" unsigned int lambo_camera_backdrop_projection_scale_bits(uint8_t*) { return 0x3F800000u; }
extern "C" float lambo_camera_sky_vertical_fov(uint8_t*) { return sky_fov; }
extern "C" float lambo_sky_target_aspect() { return sky_aspect; }
extern "C" uint32_t lambo_rain_sky(uint8_t*, int tile, int row, uint32_t original) {
    return storm_sky ? 0x80600000u + (row * 8 + tile) * 0x1000u : original;
}
extern "C" unsigned lambo_night_active(uint8_t*) { return night_sky; }
namespace lambo::night {
uint32_t sky_tile(uint8_t*, int column, int row, int circuit) {
    return 0x80400000u + ((circuit * 8 + row) * 64 + column) * 0x100u;
}
}
extern "C" unsigned lambo_rain_active(uint8_t*) { return storm_sky; }
namespace lambo::config { bool widescreen_sky_match() { return true; } }
static uint32_t donor_sky;
namespace lambo::wdc { void billboard_viewport(uint8_t*, bool) {} }
namespace lambo::wdc { uint32_t active_sky(uint8_t*) { return donor_sky; } }
namespace recomp {
void* alloc(uint8_t* rdram, size_t size) {
    static size_t offset = 0x1000000;
    auto* result = rdram + offset;
    offset += (size + 15) & ~size_t(15);
    if (offset >= 0x2000000) std::abort();
    return result;
}
}

static void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

// Each triangle as the RDP draws it: its vertices and the texture memory, tile
// and other-mode state in effect, however many commands established them.
struct Draw {
    std::array<int32_t, 12> vertices;
    std::array<uint32_t, 6> texture_memory;
    std::array<uint32_t, 4> render_tile;
    size_t mode_count;
    bool operator==(const Draw&) const = default;
};

struct Slice {
    uint32_t image;
    uint32_t vertices;
};

struct DecodedSky {
    std::vector<Draw> draws;
    std::vector<Slice> slices;
    std::vector<uint64_t> modes;
    int loads = 0;
    bool ended = false;
};

static DecodedSky decode_sky(uint8_t* rdram, uint32_t list) {
    const auto word = [&](uint32_t address) -> uint32_t {
        return static_cast<uint32_t>(MEM_W(0, static_cast<gpr>(static_cast<int32_t>(address))));
    };
    DecodedSky out;
    std::array<uint32_t, 2> image{};
    std::array<std::array<uint32_t, 2>, 8> tiles{};
    std::array<std::array<uint32_t, 2>, 8> sizes{};
    std::array<uint32_t, 6> texture_memory{};
    std::array<uint32_t, 32> cache{};
    for (uint32_t cursor = list; cursor < list + 0x40000; cursor += 8) {
        const uint32_t w0 = word(cursor);
        const uint32_t w1 = word(cursor + 4);
        const int tile = (w1 >> 24) & 7;
        switch (w0 >> 24) {
        case 0xFD: image = {w0, w1}; break;
        case 0xF5: tiles[tile] = {w0, w1}; break;
        case 0xF2: sizes[tile] = {w0, w1}; break;
        case 0xF3:
            texture_memory = {image[0], image[1], tiles[tile][0], tiles[tile][1], w0, w1};
            ++out.loads;
            break;
        case 0xE6: case 0xE7: break;
        case 0x04: { // F3DEX G_VTX
            const uint32_t count = (w0 >> 10) & 0x3F;
            const uint32_t first = ((w0 >> 16) & 0xFF) / 2;
            for (uint32_t i = 0; i < count && first + i < cache.size(); ++i) cache[first + i] = w1 + i * 16;
            out.slices.push_back({texture_memory[1], w1});
            break;
        }
        case 0xB1: // F3DEX G_TRI2
            for (const uint32_t indices : {w0, w1}) {
                Draw draw{};
                for (int corner = 0; corner < 3; ++corner) {
                    const uint32_t vertex = cache[((indices >> (16 - corner * 8)) & 0xFF) / 2];
                    for (int i = 0; i < 4; ++i) draw.vertices[corner * 4 + i] = static_cast<int32_t>(word(vertex + i * 4));
                }
                draw.texture_memory = texture_memory;
                draw.render_tile = {tiles[0][0], tiles[0][1], sizes[0][0], sizes[0][1]};
                draw.mode_count = out.modes.size();
                out.draws.push_back(draw);
            }
            break;
        case 0xB8: out.ended = true; return out;
        default: out.modes.push_back(uint64_t(w0) << 32 | w1); break;
        }
    }
    return out;
}

static int texture_runs(const std::vector<Slice>& slices) {
    int runs = 0;
    for (size_t i = 0; i < slices.size(); ++i) runs += i == 0 || slices[i].image != slices[i - 1].image;
    return runs;
}

int main() {
    lambo::render::FrameAspects cache;
    unsigned reads = 0;
    lambo::render::Aspects live{16.0f / 9.0f, 4.0f / 3.0f};
    auto read = [&] { ++reads; return live; };
    require(cache.get(read).sky == live.sky, "first sky query reads the presenter");
    live = {32.0f / 9.0f, 16.0f / 9.0f};
    require(cache.get(read).hud == 4.0f / 3.0f && reads == 1,
            "sky and HUD share a stable snapshot throughout a graphics task");
    cache.begin_frame();
    require(reads == 1, "beginning a task does not query the presenter");
    require(cache.get(read).hud == live.hud && cache.get(read).sky == live.sky && reads == 2,
            "next task observes new output size and aspect/HUD settings");
    live = {};
    cache.begin_frame();
    require(cache.get(read).sky == 0 && cache.get(read).hud == 4.0f / 3.0f && reads == 3,
            "headless fallback is cached and refreshed too");
    std::vector<uint8_t> memory(32 * 1024 * 1024);
    auto* rdram = memory.data();
    const auto word = [&](uint32_t address) -> int32_t& {
        return MEM_W(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    const auto half = [&](uint32_t address) -> int16_t& {
        return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address)));
    };
    word(0x80098238) = static_cast<int32_t>(0x80200000u);
    half(0x800CE794) = 0;
    half(0x800CE6A4) = 4;
    for (int row = 0; row < 2; ++row) {
        half(0x80089054 + row * 2) = static_cast<int16_t>(row == 0 ? 0x55 : 0xAA);
        for (int tile = 0; tile < 8; ++tile) {
            word(0x80200254 + row * 32 + tile * 4) = static_cast<int32_t>(0x80300000u + row * 0x10000 + tile * 0x1000);
        }
        for (int mirror = 0; mirror < 2; ++mirror) {
            const uint32_t source = (mirror ? 0x8011F5D0u : 0x8011F450u) + row * 192 + 64;
            for (int vertex = 0; vertex < 4; ++vertex) {
                half(source + vertex * 16) = (vertex == 0 || vertex == 3) ? 128 : 0;
                half(source + vertex * 16 + 2) = static_cast<int16_t>(128 - row * 96 - (vertex >= 2 ? 96 : 0));
                half(source + vertex * 16 + 4) = -220;
                half(source + vertex * 16 + 8) = ((vertex == 0 || vertex == 3) != bool(mirror)) ? 2016 : 0;
                half(source + vertex * 16 + 10) = vertex < 2 ? 0 : 1984;
                word(source + vertex * 16 + 12) = -1;
            }
        }
    }
    for (int track = 0; track < 6; ++track) {
        half(0x800CE794) = static_cast<int16_t>(track);
        for (int row = 0; row < 2; ++row) {
            half(0x80089054 + track * 4 + row * 2) =
                static_cast<int16_t>((0x55u << track) ^ (row ? 0xFFu : 0u));
        }
        std::vector<uint32_t> task_lists;
        for (int frame = 0; frame < 2; ++frame) {
            // Exercise the actual neighboring s16 fields: a word read of count
            // would accidentally use viewport index 2 as the two-player selector.
            half(0x800CE6A4) = static_cast<int16_t>(frame == 0 ? 2 : 4);
            word(0x800A2BFC) = static_cast<int32_t>(0x800BF240u + frame * 0x7A50);
            for (int player = 0; player < 4; ++player) {
                half(0x800CE6A6) = static_cast<int16_t>(player);
                uint32_t first_list = 0;
                for (int center = 0; center < 8; ++center) for (float phase : {0.0f, 0.01f, 64.0f, 127.99f}) {
                    std::memcpy(&word(0x80098E58), &phase, sizeof(phase));
                    half(0x800987E0) = static_cast<int16_t>(center);
                    // USA 0x80001008..28: task = slot + 0x68, DL = task + 0x1C0.
                    // 0x800A39CC holds the pointer; it is not the arena base.
                    word(0x800A39CC) = word(0x800A2BFC) + 0x1C0;
                    lambo_sky_backdrop_begin(rdram);
                    const uint32_t start = word(0x800A39CC);
                    lambo_sky_panorama_start(rdram);
                    word(0x800A39CC) += 432;
                    lambo_sky_extend_panorama(rdram);
                    require(static_cast<uint32_t>(word(0x800A39CC)) == start + 24,
                        "Extension must consume only three commands in the game's task arena");
                    require(static_cast<uint32_t>(word(start + 8)) == 0x06000000u,
                        "F3D G_DL must preserve the extended address marker");
                    const uint32_t list = word(start + 12);
                    require(list >= 0x81000000u && list < 0x82000000u,
                        "Display-list pointer must retain bit 31 and the full heap offset");
                    if (center == 0) first_list = list;
                    require(first_list == list, "A task/viewport must reuse its storage");
                    const DecodedSky sky = decode_sky(rdram, list);
                    require(sky.ended && sky.draws.size() == 2 * sky.slices.size(),
                        "Each quad must load four vertices and draw two F3D triangles");
                    require(sky.loads == texture_runs(sky.slices),
                        "Each texture must load once per run of slices that sample it");
                    size_t next_slice = 0;
                    const int radius = lambo_sky_column_radius(100.0, 32.0 / 9.0, frame == 0);
                    int quads = 0;
                    for (int band = 0; band < 4; ++band) {
                        const int row = band % 2;
                        const bool cap = band >= 2;
                        int previous_x = -radius * 128;
                        do {
                            require(++quads <= 320 && next_slice < sky.slices.size(),
                                "Angular list must fit its allocation");
                            const Slice& slice = sky.slices[next_slice++];
                            const uint32_t vertices = slice.vertices;
                            const int x0 = half(vertices + 16);
                            const int x1 = half(vertices);
                            require(x0 == previous_x && x1 > x0, "Slices must join without gaps or overlaps");
                            previous_x = x1;
                            const double mid_u = phase + std::atan(((x0 + x1) * 0.5 - phase) / 220.0)
                                * 512.0 / 3.14159265358979323846;
                            const int column = static_cast<int>(std::floor(mid_u / 128.0));
                            const int tile = ((center + column) % 8 + 8) % 8;
                            require(slice.image == static_cast<uint32_t>(word(0x80200254 + row * 32 + tile * 4)),
                                "Texture selection must follow the camera ray bearing");
                            const bool mirror = (half(0x80089054 + track * 4 + row * 2) & (1 << tile)) != 0;
                            for (int v = 0; v < 4; ++v) {
                                const double bearing = std::atan((half(vertices + v * 16) - phase) / 220.0);
                                double fraction = half(vertices + v * 16 + 8) / 2016.0;
                                if (mirror) fraction = 1.0 - fraction;
                                const double expected_bearing = ((column + fraction) * 128.0 - phase)
                                    * 3.14159265358979323846 / 512.0;
                                require(std::abs(bearing - expected_bearing) < 0.003,
                                    "Panorama must match camera bearings: 45 degrees per tile");
                                const int source_vertex = !cap ? v : row == 0
                                    ? ((v == 0 || v == 3) ? 0 : 1)
                                    : ((v == 0 || v == 3) ? 3 : 2);
                                require(half(vertices + v * 16 + 4) == -220 &&
                                    half(vertices + v * 16 + 10) == (source_vertex < 2 ? 0 : 1984) &&
                                    word(vertices + v * 16 + 12) == -1,
                                    "Depth, vertical UVs and colour must remain unchanged");
                                const int expected_y = cap && ((row == 0 && v < 2) || (row == 1 && v >= 2))
                                    ? (row == 0 ? kSkyEdgeExtent : -kSkyEdgeExtent)
                                    : 128 - row * 96 - (source_vertex >= 2 ? 96 : 0);
                                require(half(vertices + v * 16 + 2) == expected_y,
                                    "Caps must join the original edge and continue edge pixels");
                            }
                        } while (previous_x < (radius + 1) * 128);
                        require(previous_x == (radius + 1) * 128, "Every band must fill the coverage envelope");
                    }
                    require(next_slice == sky.slices.size(),
                        "Sublist must return before the original emitter restores render state");
                    lambo_sky_backdrop_end(rdram);
                }
                for (uint32_t other : task_lists) require(other != first_list, "In-flight tasks and viewports must not alias storage");
                task_lists.push_back(first_list);
            }
        }
    }
    // The batched producer must draw what the frozen per-slice producer drew.
    long long reference_loads[2]{}, batched_loads[2]{};
    const auto compare_with_reference = [&](float phase, int center) {
        std::memcpy(&word(0x80098E58), &phase, sizeof(phase));
        half(0x800987E0) = static_cast<int16_t>(center);
        word(0x800A39CC) = word(0x800A2BFC) + 0x1C0;
        lambo_sky_backdrop_begin(rdram);
        const uint32_t start = word(0x800A39CC);
        lambo_sky_panorama_start(rdram);
        word(0x800A39CC) = static_cast<int32_t>(start + 432);
        sky_reference::s_panorama_start = start;
        sky_reference::extend_panorama(rdram);
        require(static_cast<uint32_t>(word(0x800A39CC)) == start + 24, "Reference must replace the stock tiles");
        const DecodedSky expected = decode_sky(rdram, word(start + 12));
        word(0x800A39CC) = static_cast<int32_t>(start + 432);
        lambo_sky_extend_panorama(rdram);
        require(static_cast<uint32_t>(word(0x800A39CC)) == start + 24, "Batched sky must replace the stock tiles");
        const DecodedSky actual = decode_sky(rdram, word(start + 12));
        lambo_sky_backdrop_end(rdram);
        require(expected.ended && actual.ended && !expected.draws.empty(), "Both sky lists must end");
        require(actual.draws == expected.draws && actual.modes == expected.modes,
            "Batched sky must draw the reference triangles with the reference texture and mode state");
        require(actual.loads == texture_runs(expected.slices),
            "Batched sky must load each texture once per run of slices");
        reference_loads[night_sky] += expected.loads;
        batched_loads[night_sky] += actual.loads;
    };
    word(0x800A2BFC) = static_cast<int32_t>(0x800BF240u);
    struct View { int players, viewport; };
    for (int track = 0; track < 6; ++track) {
        half(0x800CE794) = static_cast<int16_t>(track);
        for (bool night : {false, true}) for (bool storm : {false, true}) {
            night_sky = night;
            storm_sky = storm;
            for (View view : {View{1, 0}, View{2, 1}, View{3, 2}, View{4, 3}}) {
                half(0x800CE6A4) = static_cast<int16_t>(view.players);
                half(0x800CE6A6) = static_cast<int16_t>(view.viewport);
                for (float aspect : {4.0f / 3.0f, 12.0f}) for (float fov : {45.0f, 100.0f})
                for (float vertical : {0.0f, -37.5f}) {
                    sky_aspect = aspect;
                    sky_fov = fov;
                    std::memcpy(&word(0x800A2F90), &vertical, sizeof(vertical));
                    for (int center : {0, 3, 7})
                        for (float phase : {0.0f, 0.01f, 0.125f, 31.875f, 64.0f, 100.5f, 127.875f, 127.99f})
                            compare_with_reference(phase, center);
                }
            }
        }
    }
    half(0x800CE794) = 0;
    half(0x800CE6A4) = 1;
    half(0x800CE6A6) = 0;
    sky_aspect = 16.0f / 9.0f;
    sky_fov = 45.0f;
    for (bool night : {false, true}) {
        night_sky = night;
        storm_sky = false;
        for (int step = 0; step < 1024; ++step) {
            compare_with_reference(step * 0.125f, step % 8);
        }
    }
    std::cout << "Sky texture loads, day " << reference_loads[0] << " -> " << batched_loads[0]
              << ", night " << reference_loads[1] << " -> " << batched_loads[1] << '\n';
    require(batched_loads[0] * 100 <= reference_loads[0] * 15,
        "Day sky texture loads must fall by at least 85 percent");
    night_sky = storm_sky = false;
    sky_aspect = 32.0f / 9.0f;
    sky_fov = 100.0f;
    word(0x800A2F90) = 0;

    // Reject stale, unaligned and overflowing cursors without writing to them.
    // Open/close the group at a valid cursor so this targets the extension seam.
    const uint32_t task = 0x800BF240u;
    word(0x800A2BFC) = static_cast<int32_t>(task);
    word(0x800A39CC) = static_cast<int32_t>(task + 0x1C0u);
    lambo_sky_backdrop_begin(rdram);
    const uint32_t missing_start = word(0x800A39CC);
    lambo_sky_extend_panorama(rdram);
    require(static_cast<uint32_t>(word(0x800A39CC)) == missing_start,
            "Missing start marker must preserve the original list");
    lambo_sky_panorama_start(rdram);
    const uint32_t replacement_start = word(0x800A39CC);
    for (uint32_t invalid : {0u, 0x800A4000u, task + 0x1B8u,
                             task + 0x1C1u, task + 0x79C0u - 32u, 0xFFFFFFF8u}) {
        word(0x800A39CC) = static_cast<int32_t>(invalid);
        lambo_sky_extend_panorama(rdram);
        require(static_cast<uint32_t>(word(0x800A39CC)) == invalid,
                "Invalid cursor must be rejected without emitting a sublist");
    }
    word(0x800A39CC) = static_cast<int32_t>(task + 0x79C0u - 40u);
    lambo_sky_extend_panorama(rdram);
    require(static_cast<uint32_t>(word(0x800A39CC)) == replacement_start + 24,
            "Valid replacement must discard original tiles and retain room for cleanup");
    word(0x800A39CC) = static_cast<int32_t>(replacement_start + 432);
    const int32_t valid_phase = word(0x80098E58);
    const float invalid_phase = 128.0f;
    std::memcpy(&word(0x80098E58), &invalid_phase, sizeof(invalid_phase));
    lambo_sky_extend_panorama(rdram);
    require(static_cast<uint32_t>(word(0x800A39CC)) == replacement_start + 432,
            "Invalid phase must preserve all original tile draws");
    word(0x80098E58) = valid_phase;
    const int32_t valid_texture = word(0x80200254);
    word(0x80200254) = static_cast<int32_t>(0x807FFFF8u);
    lambo_sky_extend_panorama(rdram);
    require(static_cast<uint32_t>(word(0x800A39CC)) == replacement_start + 432,
            "Texture load crossing RDRAM bounds must preserve all original draws");
    word(0x80200254) = valid_texture;
    word(0x800A39CC) = static_cast<int32_t>(task + 0x1C0u);
    word(0x800A2BFC) = static_cast<int32_t>(0xFFFFFFF8u);
    lambo_sky_extend_panorama(rdram);
    require(static_cast<uint32_t>(word(0x800A39CC)) == task + 0x1C0u,
            "Unknown task must be rejected before allocation or pointer arithmetic");
    lambo_sky_backdrop_end(rdram);
    // Looking east, world +X must become camera -Z on the donor sky shell.
    word(0x800A2BFC) = task;
    word(0x800A39CC) = task + 0x300;
    half(0x800CE6A6) = 0;
    lambo_sky_backdrop_begin(rdram);
    const uint32_t donor_start = word(0x800A39CC) + 24;
    word(donor_start - 16) = 0x01000040;
    word(donor_start - 12) = 0x000a6738;
    half(0x800a2dbe) = 0;
    half(task + 0xc0 + 4) = -1;
    half(task + 0xc0 + 16) = 1;
    half(task + 0xc0 + 24) = 123; // Ignore camera displacement.

    donor_sky = 0x81000000;
    word(0x800A39CC) = donor_start;
    lambo_sky_panorama_start(rdram);
    word(0x800A39CC) += 432;
    lambo_sky_extend_panorama(rdram);
    require(uint32_t(word(0x800A39CC)) == donor_start + 24 &&
            uint32_t(word(donor_start + 12)) == donor_sky, "Donor panorama calls its camera-relative shell");
    require(half(0x800a6738 + 4) == -1 && uint16_t(half(0x800a6738 + 36)) == 0xc000 &&
            uint16_t(half(0x800a6738 + 48)) == 0x4000 &&
            half(0x800a6738 + 24) == 0, "Sky view matrix includes yaw and omits camera displacement");
    lambo_sky_backdrop_end(rdram);
    std::cout << "Sky display-list geometry, textures, task storage and bounds passed\n";
}
