#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <utility>
#include <vector>

#include "recomp.h"
#include "lambo_sky_panorama.h"
#include "lambo_render_aspect.h"
#include "lambo_sky_art.h"
#include "lambo_weather.h"
#include "rt64_extended_gbi.h"

extern "C" float lambo_sky_sun_line(uint8_t*, int, float);
extern "C" void lambo_sky_backdrop_begin(uint8_t*);
extern "C" void lambo_sky_backdrop_end(uint8_t*);
static float sky_fov = 100.0f;
static float sky_aspect = 32.0f / 9.0f;
static bool night_sky;
static bool storm_sky;
static bool modern_rain;
static lambo::weather::Now weather_now; // for skies that the port chose
extern "C" float lambo_camera_sky_vertical_fov(uint8_t*) { return sky_fov; }
extern "C" float lambo_sky_target_aspect() { return sky_aspect; }
extern "C" uint32_t lambo_rain_sky(uint8_t*, int tile, int row, uint32_t original) {
    return storm_sky ? 0x80600000u + (row * 8 + tile) * 0x1000u : original;
}
extern "C" unsigned lambo_rain_style(uint8_t*) { return !storm_sky ? 0 : modern_rain ? 2 : 1; }
extern "C" uint32_t lambo_rain_cloud_tile(uint8_t*, int column, int row) { return 0x80500000u + (row * 64 + column) * 0x100u; }
namespace lambo::weather {
Now now(uint8_t*) { return weather_now.chosen ? weather_now : Now{false, {0, night_sky ? 1.0f : 0.0f, storm_sky}}; }
}
namespace lambo::sky {
uint32_t sunset_tile(uint8_t*, int column, int row, int track, uint32_t) {
    return 0x80700000u + ((track * 8 + row) * 64 + column) * 0x100u;
}
}
namespace lambo::night {
uint32_t sky_tile(uint8_t*, int column, int row, int circuit) {
    return 0x80400000u + ((circuit * 8 + row) * 64 + column) * 0x100u;
}
}
extern "C" unsigned lambo_rain_active(uint8_t*) { return storm_sky || night_sky; }
namespace lambo::config { bool widescreen_sky_match() { return true; } }
static uint32_t donor_sky;
static bool mirror_drawing = false;
namespace lambo::mirror { bool drawing() { return mirror_drawing; } }
namespace lambo::wdc { void billboard_viewport(uint8_t*, bool) {} }
namespace lambo::wdc { uint32_t active_sky(uint8_t*) { return donor_sky; } }
static int allocations = 0;
namespace recomp {
void* alloc(uint8_t* rdram, size_t size) {
    ++allocations;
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

using Vector = SkyVector;
static double dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static Vector cross(const Vector& a, const Vector& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

struct Triangle {
    std::array<Vector, 3> at;
    std::array<std::array<double, 2>, 3> uv;
    uint32_t image;
    double alpha; // over what is drawn before it
};
struct DecodedSky {
    std::vector<Triangle> triangles;
    std::vector<uint64_t> modes;
    int loads = 0, texture_runs = 0;
    bool ended = false;
};

static DecodedSky decode_sky(uint8_t* rdram, uint32_t list) {
    const auto word = [&](uint32_t address) -> uint32_t {
        return static_cast<uint32_t>(MEM_W(0, static_cast<gpr>(static_cast<int32_t>(address))));
    };
    const auto half = [&](uint32_t address) { return MEM_H(0, static_cast<gpr>(static_cast<int32_t>(address))); };
    DecodedSky out;
    uint32_t image = 0, loaded = 0, vertices = 0, previous = 0;
    double alpha = 1;
    for (uint32_t cursor = list; cursor < list + 0x40000; cursor += 8) {
        const uint32_t w0 = word(cursor), w1 = word(cursor + 4);
        switch (w0 >> 24) {
        case 0xFD: image = w1; break;
        case 0xF3: loaded = image; ++out.loads; break;
        case 0xF5: case 0xF2: case 0xE6: case 0xE7: break;
        case 0x04:
            require(w0 == 0x0400103Fu, "Each quad loads four vertices into the first cache slots");
            vertices = w1;
            out.texture_runs += loaded != previous;
            previous = loaded;
            break;
        case 0xB1:
            for (const uint32_t indices : {w0, w1}) {
                Triangle triangle{};
                triangle.image = loaded;
                triangle.alpha = alpha;
                for (int corner = 0; corner < 3; ++corner) {
                    const uint32_t vertex = vertices + ((indices >> (16 - corner * 8)) & 0xFF) / 2 * 16;
                    for (int axis = 0; axis < 3; ++axis) triangle.at[corner][axis] = half(vertex + axis * 2) / kSkyVertexScale;
                    triangle.uv[corner] = {double(half(vertex + 8)), double(half(vertex + 10))};
                    require(word(vertex + 12) == 0xFFFFFFFFu, "Vertices keep the original colour");
                }
                out.triangles.push_back(triangle);
            }
            break;
        case 0xFA: alpha = (w1 & 255) / 255.0; break;
        case 0xB8: out.ended = true; return out;
        default: out.modes.push_back(uint64_t(w0) << 32 | w1); break;
        }
    }
    return out;
}

// Where a direction from the middle of the ring meets the drawn sky.
struct Hit { uint32_t image; double s, t, alpha; };
static std::vector<Hit> find_hits(const DecodedSky& sky, const Vector& direction) {
    std::vector<Hit> hits;
    for (const auto& triangle : sky.triangles) {
        const Vector weight{dot(direction, cross(triangle.at[1], triangle.at[2])),
                            dot(direction, cross(triangle.at[2], triangle.at[0])),
                            dot(direction, cross(triangle.at[0], triangle.at[1]))};
        const double volume = dot(triangle.at[0], cross(triangle.at[1], triangle.at[2]));
        const double sum = weight[0] + weight[1] + weight[2];
        // In front of the camera, and inside or on an edge.
        if (volume == 0 || sum / volume <= 0) continue;
        const Vector share{weight[0] / sum, weight[1] / sum, weight[2] / sum};
        if (*std::min_element(share.begin(), share.end()) < -1e-9) continue;
        Hit hit{triangle.image, 0, 0, triangle.alpha};
        for (int i = 0; i < 3; ++i) { hit.s += share[i] * triangle.uv[i][0]; hit.t += share[i] * triangle.uv[i][1]; }
        hits.push_back(hit);
    }
    return hits;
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
    // A camera as guest/race_camera.c leaves it: a view matrix for row vectors, with
    // the camera's axes in its columns. Heading is measured from +Z towards +X.
    struct Pose { double heading, pitch, roll; };
    std::array<Vector, 3> axes{};
    const auto aim = [&](int camera, const Pose& pose) {
        const double h = pose.heading * kSkyPi / 180, p = pose.pitch * kSkyPi / 180, r = pose.roll * kSkyPi / 180;
        const Vector forward{std::sin(h) * std::cos(p), std::sin(p), std::cos(h) * std::cos(p)};
        const Vector right = lambo_sky_normal(cross(forward, {0, 1, 0})), up = cross(right, forward);
        for (int i = 0; i < 3; ++i) {
            axes[0][i] = right[i] * std::cos(r) + up[i] * std::sin(r);
            axes[1][i] = up[i] * std::cos(r) - right[i] * std::sin(r);
            axes[2][i] = -forward[i];
        }
        half(0x800A2DBE) = static_cast<int16_t>(camera);
        const uint32_t view = word(0x800A2BFC) + 0xC0 + camera * 64;
        for (int i = 0; i < 16; ++i) {
            const double value = i == 15 ? 1 : i >= 12 ? 777 : i % 4 == 3 ? 0 : axes[i % 4][i / 4];
            const int32_t fixed = static_cast<int32_t>(std::lround(value * 65536));
            half(view + i * 2) = static_cast<int16_t>(fixed >> 16);
            half(view + 32 + i * 2) = static_cast<int16_t>(fixed);
        }
    };
    const uint32_t sky_matrix = 0x800A6738u + 64;
    // The game's emitter: two matrices and a state call, then six tiles of 72 bytes.
    const auto draw = [&]() -> uint32_t {
        word(0x800A39CC) = word(0x800A2BFC) + 0x1C0;
        lambo_sky_backdrop_begin(rdram);
        word(0x800A39CC) += 24;
        const uint32_t start = word(0x800A39CC);
        word(start - 16) = 0x01000040;
        word(start - 12) = static_cast<int32_t>(sky_matrix & 0x1FFFFFFF);
        lambo_sky_panorama_start(rdram);
        word(0x800A39CC) += 432;
        lambo_sky_extend_panorama(rdram);
        require(static_cast<uint32_t>(word(0x800A39CC)) == start + 24,
            "Extension must consume only three commands in the game's task arena");
        require(static_cast<uint32_t>(word(start - 16)) == 0x01020040u,
            "The view matrix must replace the panorama's own");
        require(static_cast<uint32_t>(word(start + 8)) == 0x06000000u,
            "F3D G_DL must preserve the extended address marker");
        lambo_sky_backdrop_end(rdram);
        return word(start + 12);
    };
    const auto track_setup = [&](int track) {
        half(0x800CE794) = static_cast<int16_t>(track);
        for (int row = 0; row < 2; ++row)
            half(0x80089054 + track * 4 + row * 2) = static_cast<int16_t>((0x55u << track) ^ (row ? 0xFFu : 0u));
    };

    // Look in many directions, and follow lines of sight across the whole view. Each
    // must meet the artwork that belongs to that direction.
    size_t most = 0, checked = 0;
    const auto look = [&](int track, const Pose& pose, bool two_player) {
        const DecodedSky sky = decode_sky(rdram, draw());
        require(sky.ended && !sky.triangles.empty(), "The sky list must end");
        // The far plane is 275 units away with three or four players (0x8008D6E4).
        for (const auto& triangle : sky.triangles)
            for (const Vector& at : triangle.at)
                require(std::sqrt(dot(at, at)) * kSkyVertexScale / kSkyMatrixDivisor < 275.0,
                    "The sky must be nearer than every far plane");
        require(sky.loads == sky.texture_runs, "A texture must load once for each run of quads that sample it");
        require(sky.modes.size() == 3u + (storm_sky || night_sky), "The list must save, set and restore the texture mode only");
        most = std::max(most, sky.triangles.size());
        const double height = std::tan(sky_fov * kSkyPi / 360), width = height * sky_aspect * (two_player ? 2 : 1);
        for (int column = -4; column <= 4; ++column) for (int line = -4; line <= 4; ++line) {
            Vector sight{};
            for (int i = 0; i < 3; ++i)
                sight[i] = axes[0][i] * width * column / 4.0 + axes[1][i] * height * line / 4.0 - axes[2][i];
            // Off the seams between pieces, where two of them meet.
            sight[0] += 1.3e-4; sight[2] += 0.7e-4;
            const auto hits = find_hits(sky, sight);
            require(!hits.empty() && hits.size() <= 2, "Every line of sight must meet the sky once");
            const double across = std::hypot(sight[0], sight[2]);
            double units = std::atan2(-sight[0], sight[2]) * kSkyTiles * kSkyTileUnits / (2 * kSkyPi);
            if (units < 0) units += kSkyTiles * kSkyTileUnits;
            const double up = kSkyRadius * sight[1] / across;
            if (std::abs(up) > 126 || std::abs(up - 32) < 1 || std::abs(up + 64) < 1) continue; // edges of the art
            const int tile = static_cast<int>(units / kSkyTileUnits) % kSkyTiles;
            const double fraction = units / kSkyTileUnits - tile;
            if (fraction < 0.01 || fraction > 0.99) continue;
            const int row = up < 32;
            const bool cap = up < -64; // each slice of a cap gathers to its own middle
            const Hit& hit = hits.front();
            if (night_sky) {
                require(hit.image >= 0x80400000u && hit.image < 0x80600000u, "Night draws the port's artwork");
                continue;
            }
            if (storm_sky && modern_rain) {
                require(hit.image >= 0x80500000u && hit.image < 0x80520000u, "Modern rain draws fine clouds");
                continue;
            }
            const uint32_t art = storm_sky ? 0x80600000u + (row * 8 + tile) * 0x1000u : word(0x80200254 + row * 32 + tile * 4);
            require(hit.image == art, "Texture selection must follow the line of sight");
            const bool mirror = (half(0x80089054 + track * 4 + row * 2) & (1 << tile)) != 0;
            require(std::abs(hit.s / 2016 - (mirror ? 1 - fraction : fraction)) < (cap ? 0.0665 : 0.004),
                "Artwork must keep its bearing: 45 degrees a tile");
            if (cap || storm_sky) continue;
            // The same angle for a unit up as for a unit across, so nothing is stretched.
            const double expected = ((row ? 32 : 128) - up) / 96 * 1984;
            require(std::abs(hit.t - expected) < 12, "Artwork must keep its height and proportions");
            ++checked;
        }
    };
    for (int frame = 0; frame < 2; ++frame) {
        word(0x800A2BFC) = static_cast<int32_t>(0x800BF240u + frame * 0x7A50);
        for (int track = 0; track < 6; ++track) {
            track_setup(track);
            for (bool night : {false, true}) for (bool storm : {false, true}) {
                if (night && storm) continue;
                night_sky = night;
                storm_sky = storm;
                modern_rain = frame == 1;
                for (int players : {1, 2, 4}) {
                    half(0x800CE6A4) = static_cast<int16_t>(players);
                    half(0x800CE6A6) = static_cast<int16_t>(players - 1);
                    for (float aspect : {4.0f / 3.0f, 32.0f / 9.0f}) for (float fov : {20.0f, 40.0f, 100.0f}) {
                        sky_aspect = aspect;
                        sky_fov = fov;
                        for (const Pose& pose : {Pose{0, 0, 0}, Pose{91, -12, 3}, Pose{200, 30, -25}, Pose{317, -60, 0},
                                                 Pose{45, 85, 40}, Pose{179.9, -4, 180}}) {
                            aim(players - 1, pose);
                            look(track, pose, players == 2);
                        }
                    }
                }
            }
        }
    }
    night_sky = storm_sky = false;

    // A changing race: one sky lies over the other, and each line of sight meets both.
    const auto fade = [&](const lambo::weather::State& state, uint32_t below, uint32_t above, double share) {
        weather_now = {true, state};
        const DecodedSky sky = decode_sky(rdram, draw());
        require(sky.ended, "A sky that fades must end");
        for (int column = -3; column <= 3; ++column) {
            Vector sight{};
            for (int i = 0; i < 3; ++i) sight[i] = axes[0][i] * column * 0.13 + axes[1][i] * 0.11 - axes[2][i];
            sight[0] += 1.3e-4; sight[2] += 0.7e-4;
            double lower = 0, upper = 0;
            for (const Hit& hit : find_hits(sky, sight)) {
                const uint32_t art = hit.image & 0xFFF00000u;
                if (art == below) { require(hit.alpha == 1 && upper == 0, "The lower sky is solid and comes first"); lower = 1; }
                if (art == above) upper = hit.alpha;
            }
            require(lower == 1 && std::abs(upper - share) < 0.01, "Both skies cover the view");
        }
        return sky.modes.size();
    };
    half(0x800CE6A4) = 1; half(0x800CE6A6) = 0;
    sky_aspect = 16.0f / 9.0f; sky_fov = 60.0f;
    track_setup(0);
    aim(0, {33, 6, 0});
    fade({0.4f, 0, false}, 0x80300000u, 0x80700000u, 0.4);
    fade({0.3f, 0.7f, false}, 0x80700000u, 0x80400000u, 0.7);
    fade({1, 0, false}, 0x80700000u, 0x80900000u, 0);
    fade({0, 1, true}, 0x80400000u, 0x80900000u, 0);
    // A chosen evening goes before the sky of an imported course, and a chosen day does not.
    donor_sky = 0x80123450u;
    fade({1, 0, false}, 0x80700000u, 0x80900000u, 0);
    weather_now = {true, {}};
    require(draw() == donor_sky, "By day an imported course keeps its own sky");
    donor_sky = 0;
    weather_now = {};
    require(checked > 10000, "The lines of sight must reach the artwork");
    sky_aspect = 16.0f / 9.0f;
    sky_fov = 40.0f;
    half(0x800CE6A4) = 1;
    half(0x800CE6A6) = 0;
    track_setup(0);
    word(0x800A2BFC) = static_cast<int32_t>(0x800BF240u);
    // Turn on the spot through every degree. The view covers a part of the ring only.
    for (int heading = 0; heading < 360; ++heading) {
        aim(0, {double(heading), -5, 0});
        look(0, {}, false);
    }
    aim(0, {0, 0, 0});
    require(decode_sky(rdram, draw()).triangles.size() < 4 * kSkySlices * 2, "Pieces behind the camera must be left out");

    // Each task and viewport has its own storage, and keeps it.
    std::vector<uint32_t> lists;
    for (int frame = 0; frame < 2; ++frame) for (int player = 0; player < 4; ++player) {
        word(0x800A2BFC) = static_cast<int32_t>(0x800BF240u + frame * 0x7A50);
        half(0x800CE6A6) = static_cast<int16_t>(player);
        aim(player, {10.0 * player, 0, 0});
        const uint32_t list = draw();
        require(list >= 0x81000000u && list < 0x82000000u,
            "Display-list pointer must retain bit 31 and the full heap offset");
        require(draw() == list, "A task/viewport must reuse its storage");
        for (uint32_t other : lists) require(other != list, "In-flight tasks and viewports must not alias storage");
        lists.push_back(list);
    }
    word(0x800A2BFC) = static_cast<int32_t>(0x800BF240u);
    half(0x800CE6A6) = 0;
    // Guest memory is never given back, so every kind of sky shares one piece of it.
    require(allocations <= 2 * 4, "One piece of memory for each task and viewport");

    // The flare's line goes through the place where the sky's sun is drawn.
    half(0x800A2FB8) = 186;
    for (const Pose& pose : {Pose{186, 0, 0}, Pose{200, 4, 0}, Pose{170, -6, 8}, Pose{186, 14, -20}}) {
        aim(0, pose);
        draw();
        const double heading = 186 * kSkyPi / 180;
        const Vector sun{kSkyRadius * std::sin(heading), kSkySunHeight, kSkyRadius * std::cos(heading)};
        const double depth = -dot(sun, axes[2]), height = std::tan(sky_fov * kSkyPi / 360);
        const double x = 160 + 160 * dot(sun, axes[0]) / (depth * height * sky_aspect);
        const double y = 120 - 120 * dot(sun, axes[1]) / (depth * height);
        require(std::abs(160 - 1.5 * lambo_sky_sun_line(rdram, 0, 99) - x) < 0.1 &&
                std::abs(55 - 1.5 * lambo_sky_sun_line(rdram, 1, 99) - y) < 0.1, "The flare must stay on the sun");
    }
    aim(0, {6, 0, 0});
    draw();
    require(lambo_sky_sun_line(rdram, 0, 99) == 1000 && lambo_sky_sun_line(rdram, 1, 99) == 99,
        "A sun behind the camera is out of the view");
    half(0x800CE6A4) = 2;
    require(lambo_sky_sun_line(rdram, 0, 99) == 99, "Split screen keeps the authored line");
    half(0x800CE6A4) = 1;

    // Reject stale, unaligned and overflowing cursors without writing to them.
    // Open/close the group at a valid cursor so this targets the extension seam.
    const uint32_t task = 0x800BF240u;
    word(0x800A2BFC) = static_cast<int32_t>(task);
    word(0x800A39CC) = static_cast<int32_t>(task + 0x1C0u);
    lambo_sky_backdrop_begin(rdram);
    word(0x800A39CC) += 24;
    const uint32_t missing_start = word(0x800A39CC);
    word(missing_start - 16) = 0x01000040;
    word(missing_start - 12) = static_cast<int32_t>(sky_matrix & 0x1FFFFFFF);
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
    aim(0, {0, 0, 0});
    word(0x800A39CC) = static_cast<int32_t>(task + 0x79C0u - 40u);
    lambo_sky_extend_panorama(rdram);
    require(static_cast<uint32_t>(word(0x800A39CC)) == replacement_start + 24,
            "Valid replacement must discard original tiles and retain room for cleanup");
    word(0x800A39CC) = static_cast<int32_t>(replacement_start + 432);
    // Without the emitter's own matrix command there is nothing safe to replace.
    for (const auto& [command, matrix] : {std::pair{0x01020040u, sky_matrix}, {0x01000040u, sky_matrix + 8},
                                          {0x01000040u, 0x800B6738u}}) {
        word(replacement_start - 16) = static_cast<int32_t>(command);
        word(replacement_start - 12) = static_cast<int32_t>(matrix & 0x1FFFFFFF);
        lambo_sky_extend_panorama(rdram);
        require(static_cast<uint32_t>(word(0x800A39CC)) == replacement_start + 432,
                "An unknown matrix must preserve all original tile draws");
    }
    word(replacement_start - 16) = 0x01000040;
    word(replacement_start - 12) = static_cast<int32_t>(sky_matrix & 0x1FFFFFFF);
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
    std::memset(rdram + (task - 0x80000000u) + 0xC0, 0, 256);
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
    require(half(0x800a6738 + 4) == -1 && uint16_t(half(0x800a6738 + 36)) == 0xe000 &&
            uint16_t(half(0x800a6738 + 48)) == 0x2000 &&
            half(0x800a6738 + 24) == 0, "Sky view matrix includes yaw and omits camera displacement");
    lambo_sky_backdrop_end(rdram);

    // The rear-view mirror's sky is part of its small reversed picture; the others fill
    // the window behind their view.
    for (const bool mirror : {false, true}) {
        mirror_drawing = mirror;
        const uint32_t first = task + 0x300;
        word(0x800A39CC) = static_cast<int32_t>(first);
        lambo_sky_backdrop_begin(rdram);
        uint32_t group = 0;
        for (uint32_t at = first; at < uint32_t(word(0x800A39CC)); at += 8)
            if (uint32_t(word(at)) == ((RT64_EXTENDED_OPCODE << 24) | G_EX_MATRIXGROUP_V1)) group = uint32_t(word(at + 8));
        lambo_sky_backdrop_end(rdram);
        require(group != 0 && ((group >> 26) & 1) == uint32_t(mirror), "Only the mirror's sky is marked as reversed");
    }
    mirror_drawing = false;
    std::cout << "At most " << most << " triangles a view\n";
    std::cout << "Sky display-list geometry, textures, task storage and bounds passed\n";
}
