#include "lambo_car_paint.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "lambo_config.h"
#include "lambo_mod_gameplay.h"
#include "lambo_night.h"
#include "lambo_rain.h"
#include "lambo_sky_panorama.h"
#include "lambo_track.h"
#include "lambo_vehicle.h"
#include "lambo_wdc_track.h"
#include "recomp.h"

namespace lambo::paint {
namespace {

constexpr std::uint32_t kLighting = 0x00020000u; // F3DEX geometry mode
constexpr unsigned kAtParent = 4;                // OBJECT_AT_PARENT in guest/game_constants.h
constexpr double kArtHeight = 128.0;

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
std::uint32_t word(std::uint8_t* rdram, std::uint32_t address) { return static_cast<std::uint32_t>(MEM_W(0, at(address))); }

Color from_5551(unsigned value) {
    return {float(value >> 11 & 31) / 31.0f, float(value >> 6 & 31) / 31.0f, float(value >> 1 & 31) / 31.0f};
}

struct Sky {
    int track = 0, weather = 0; // 0 is the circuit's own, 1 and 2 rain, 3 night
    std::uint32_t header = 0, sum = 0;
    bool operator==(const Sky&) const = default;
};

std::uint32_t texture_of(std::uint8_t* rdram, std::uint32_t header, int row, int tile) {
    const std::uint32_t image = word(rdram, header + std::uint32_t(offsetof(LamboTrackHeader, sky_textures)) + std::uint32_t(row * LAMBO_SKY_TILES + tile) * 4);
    return image >= 0x80000000u && image <= 0x80800000u - 4096u ? image : 0;
}

// The same tiles, corners and mirroring as in lambo_sky_widescreen.cpp.
Color circuit_sky(std::uint8_t* rdram, const Sky& sky, double units, double height) {
    const int tile = std::clamp(int(units / kSkyTileUnits), 0, kSkyTiles - 1);
    const int row = height >= 0.0 ? 0 : 1;
    const std::uint32_t image = texture_of(rdram, sky.header, row, tile);
    if (!image) return {0.5f, 0.6f, 0.7f};
    const bool mirrored = half(rdram, 0x80089054u + std::uint32_t(sky.track * 4 + row * 2)) & (1 << tile);
    const std::uint32_t corners = (mirrored ? 0x8011F5D0u : 0x8011F450u) + std::uint32_t(row) * 192 + 64;
    const auto corner = [&](int vertex, int offset) { return double(half(rdram, corners + std::uint32_t(vertex * 16 + offset))); };
    const double across = units / kSkyTileUnits - tile;
    const double top = corner(1, 2), bottom = corner(2, 2);
    const double down = top != bottom ? std::clamp((top - height) / (top - bottom), 0.0, 1.0) : 0.0;
    const double u = (corner(1, 8) + across * (corner(0, 8) - corner(1, 8))) / 32.0;
    const double v = (corner(1, 10) + down * (corner(2, 10) - corner(1, 10))) / 32.0;
    const int x = std::clamp(int(u), 0, 63), y = std::clamp(int(v), 0, 31);
    return from_5551(std::uint16_t(half(rdram, image + std::uint32_t(y * 64 + x) * 2)));
}

Color weather_sky(const Sky& sky, double units, double height) {
    const double along = units / (kSkyTiles * kSkyTileUnits), down = (kArtHeight - height) / (2 * kArtHeight);
    if (sky.weather == 3) {
        const std::uint32_t color = lambo::night::sky_color(int(along * 2048), std::clamp(int(down * 256), 0, 255), sky.track);
        return {float(color >> 24) / 255.0f, float(color >> 16 & 255) / 255.0f, float(color >> 8 & 255) / 255.0f};
    }
    return from_5551(lambo::rain::cloud_pixel(int(along * 512), std::clamp(int(down * 64), 0, 63), sky.weather == 2));
}

// Game thread only.
Sky drawn;
std::shared_ptr<const Panorama> panorama;
std::array<float, kObjects> outdoors{};

} // namespace

CarSurfaceClass classify(const Draw& draw) {
    if ((draw.matrix_id & kCarGroupMask) != kCarGroup) return CarSurfaceClass::None;
    if (draw.other_mode == 0x00504A50u && draw.combine_high == 0xFC121824u && draw.combine_low == 0xFF33FFFFu) return CarSurfaceClass::CarGlass;
    if (!(draw.geometry & kLighting)) return CarSurfaceClass::None;
    // The body has the first matrix of its group and each wheel one of the next four.
    if (draw.order > 4) return CarSurfaceClass::None;
    return draw.order == 0 ? CarSurfaceClass::CarBodyPaint : CarSurfaceClass::CarChromeWheel;
}

Panorama make_panorama(const std::function<Color(double units, double height)>& sky) {
    Panorama result;
    result.pixels.resize(std::size_t(Panorama::kWidth) * Panorama::kHeight * 4);
    constexpr double kUnits = kSkyTiles * kSkyTileUnits, kColumn = kUnits / Panorama::kWidth;
    // The road reflects a dull, dark share of the light above it.
    Color horizon{};
    for (int x = 0; x < Panorama::kWidth; ++x) {
        const Color color = sky((x + 0.5) * kColumn, 24.0);
        for (int c = 0; c < 3; ++c) horizon[c] += color[c] / Panorama::kWidth;
    }
    const float grey = (horizon[0] + horizon[1] + horizon[2]) / 3.0f;
    for (int y = 0; y < Panorama::kHeight; ++y) {
        const double angle = (0.5 - (y + 0.5) / Panorama::kHeight) * kSkyPi;
        const double height = std::clamp(kSkyRadius * std::tan(angle), -kArtHeight + 1, kArtHeight - 1);
        // The land hides the lowest part of the sky, and meets it without a hard edge.
        const float ground = float(std::clamp(0.5 - angle / 0.07, 0.0, 1.0));
        for (int x = 0; x < Panorama::kWidth; ++x) {
            const Color first = sky((x + 0.25) * kColumn, height), second = sky((x + 0.75) * kColumn, height);
            for (int c = 0; c < 3; ++c) {
                const float land = 0.30f * (0.7f * grey + 0.3f * horizon[c]);
                const float value = (1.0f - ground) * 0.5f * (first[c] + second[c]) + ground * land;
                result.pixels[(std::size_t(y) * Panorama::kWidth + x) * 4 + c] = std::uint8_t(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
            }
            result.pixels[(std::size_t(y) * Panorama::kWidth + x) * 4 + 3] = 255;
        }
    }
    return result;
}

std::shared_ptr<const Scene> capture(std::uint8_t* rdram) {
    if (lambo::config::choice(lambo::config::Choice::CarReflections) == 0) return {};
    Sky sky;
    sky.header = word(rdram, LAMBO_GUEST_TRACK_HEADER_ADDR);
    sky.track = half(rdram, 0x800CE794u); // circuit
    if (sky.header < 0x80000000u || sky.header >= 0x80800000u - sizeof(LamboTrackHeader) || sky.track < 0 || sky.track >= 6) return {};
    const unsigned rain = lambo_rain_active(rdram);
    const bool imported = lambo::wdc::active_sky(rdram) != 0;
    sky.weather = lambo_night_active(rdram) ? 3 : rain ? ((rain & 3) == 2 ? 2 : 1) : imported ? 4 : 0;
    if (sky.weather == 0) {
        // A few pixels of each tile tell when another sky was loaded.
        for (int tile = 0; tile < LAMBO_SKY_ROWS * LAMBO_SKY_TILES; ++tile) {
            const std::uint32_t image = texture_of(rdram, sky.header, tile / LAMBO_SKY_TILES, tile % LAMBO_SKY_TILES);
            if (!image) return {};
            for (std::uint32_t offset = 0; offset < 4096; offset += 260) sky.sum = sky.sum * 31 + word(rdram, image + offset / 4 * 4);
        }
    }
    if (!panorama || !(sky == drawn)) {
        drawn = sky;
        panorama = std::make_shared<Panorama>(make_panorama([&](double units, double height) -> Color {
            if (sky.weather == 4) { // An imported course draws its sky as a model.
                const float up = float(std::clamp(height / kArtHeight, 0.0, 1.0));
                return {0.78f - 0.36f * up, 0.84f - 0.26f * up, 0.92f - 0.10f * up};
            }
            return sky.weather == 0 ? circuit_sky(rdram, sky, units, height) : weather_sky(sky, units, height);
        }));
        outdoors.fill(1.0f);
    }

    auto scene = std::make_shared<Scene>();
    scene->panorama = panorama;
    // Where the sky shows the sun: lambo_sky_sun_line has the evidence for the heading.
    const double heading = half(rdram, 0x800A2FB8u) * kSkyPi / 180.0;
    const SkyVector sun = lambo_sky_normal({kSkyRadius * std::sin(heading), kSkySunHeight, kSkyRadius * std::cos(heading)});
    for (int axis = 0; axis < 3; ++axis) scene->sun[axis] = float(sun[axis]);
    scene->sun_light = sky.weather == 0 || sky.weather == 4 ? 1.0f : 0.0f;
    for (int object = 0; object < kObjects; ++object) {
        gpr record = at(LAMBO_VEHICLE_BASE + std::uint32_t(object) * sizeof(LamboVehicleRecord));
        const int parent = MEM_H(offsetof(LamboVehicleRecord, parent_object), record);
        if ((MEM_HU(offsetof(LamboVehicleRecord, flags), record) & kAtParent) && parent >= 0 && parent < kObjects)
            record = at(LAMBO_VEHICLE_BASE + std::uint32_t(parent) * sizeof(LamboVehicleRecord));
        // The row of the circuit's lights: odd in a tunnel. guest/race_world.h, Environment.
        const float target = MEM_H(offsetof(LamboVehicleRecord, light), record) & 1 ? 0.08f : 1.0f;
        outdoors[object] += (target - outdoors[object]) * 0.2f;
        scene->outdoors[object] = outdoors[object];
    }
    return scene;
}

} // namespace lambo::paint
