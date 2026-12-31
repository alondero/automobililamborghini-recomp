#include "lambo_car_paint.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "lambo_config.h"
#include "lambo_night.h"
#include "lambo_rain.h"
#include "lambo_sky_art.h"
#include "lambo_sky_panorama.h"
#include "lambo_track.h"
#include "lambo_vehicle.h"
#include "lambo_weather.h"
#include "lambo_wdc_track.h"
#include "recomp.h"

namespace lambo::paint {
namespace {

constexpr std::uint32_t kLighting = 0x00020000u; // F3DEX geometry mode
constexpr unsigned kAtParent = 4;                // OBJECT_AT_PARENT in guest/game_constants.h
constexpr double kArtHeight = 128.0, kArtSpan = 192.0; // the sky's top edge, and down to its bottom edge

gpr at(std::uint32_t address) { return static_cast<gpr>(static_cast<std::int32_t>(address)); }
int half(std::uint8_t* rdram, std::uint32_t address) { return MEM_H(0, at(address)); }
std::uint32_t word(std::uint8_t* rdram, std::uint32_t address) { return static_cast<std::uint32_t>(MEM_W(0, at(address))); }

// What the sky shows besides the weather's own pictures.
enum Picture { kCircuit, kSoftRain, kRetroRain, kNight, kImported, kSunset };

Color from_5551(unsigned value) {
    return {float(value >> 11 & 31) / 31.0f, float(value >> 6 & 31) / 31.0f, float(value >> 1 & 31) / 31.0f};
}

struct Sky {
    int track = 0, picture = kCircuit;
    std::uint32_t header = 0, sum = 0;
    bool operator==(const Sky&) const = default;
};

Color weather_sky(const Sky& sky, double units, double height) {
    const double along = units / (kSkyTiles * kSkyTileUnits), down = (kArtHeight - height) / kArtSpan;
    if (sky.picture != kRetroRain) {
        const int x = std::clamp(int(along * 2048), 0, 2047), y = std::clamp(int(down * 256), 0, 255);
        const std::uint32_t color = sky.picture == kNight ? lambo::night::sky_color(x, y, sky.track) : lambo::rain::cloud_color(x, y);
        return {float(color >> 24) / 255.0f, float(color >> 16 & 255) / 255.0f, float(color >> 8 & 255) / 255.0f};
    }
    return from_5551(lambo::rain::cloud_pixel(int(along * 512), std::clamp(int(down * 64), 0, 63), false));
}

Color imported_sky(double height) { // An imported course draws its sky as a model.
    const float up = float(std::clamp(height / kArtHeight, 0.0, 1.0));
    return {0.78f - 0.36f * up, 0.84f - 0.26f * up, 0.92f - 0.10f * up};
}

// Game thread only.
std::array<float, kObjects> outdoors{};

// The two skies of a changing race stay ready while one fades into the other.
std::shared_ptr<const Panorama> panorama_of(std::uint8_t* rdram, const Sky& sky) {
    struct Entry { Sky sky; std::shared_ptr<const Panorama> panorama; };
    static std::array<Entry, 2> entries;
    static std::size_t oldest = 0;
    for (const Entry& entry : entries)
        if (entry.panorama && entry.sky == sky) return entry.panorama;
    Entry& entry = entries[oldest];
    oldest = (oldest + 1) % entries.size();
    entry = {sky, std::make_shared<Panorama>(make_panorama([&](double units, double height) -> Color {
        switch (sky.picture) {
        case kCircuit: return lambo::sky::circuit_color(rdram, sky.header, sky.track, units, height);
        case kSunset: return lambo::sky::sunset_color(rdram, sky.header, sky.track, units, height);
        case kImported: return imported_sky(height);
        default: return weather_sky(sky, units, height);
        }
    }))};
    return entry.panorama;
}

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
    const lambo::weather::Now now = lambo::weather::now(rdram);
    const lambo::weather::SkyMix mix = lambo::weather::sky(now.state);
    const bool imported = lambo::wdc::active_sky(rdram) != 0;
    const auto picture = [&](lambo::weather::Sky wanted) {
        const unsigned rain = lambo_rain_style(rdram);
        switch (wanted) {
        case lambo::weather::Sky::Night: return kNight;
        case lambo::weather::Sky::Sunset: return kSunset;
        case lambo::weather::Sky::Storm: if (rain) return rain == 1 ? kRetroRain : kSoftRain; break;
        default: break;
        }
        return imported ? kImported : kCircuit;
    };
    if (sky.header < 0x80000000u || sky.header >= 0x80800000u - sizeof(LamboTrackHeader) || sky.track < 0 || sky.track >= 6) return {};
    // A few pixels of each tile tell when another sky was loaded.
    if (mix.below == lambo::weather::Sky::Day || mix.below == lambo::weather::Sky::Sunset) {
        for (int tile = 0; tile < LAMBO_SKY_ROWS * LAMBO_SKY_TILES; ++tile) {
            const std::uint32_t image = lambo::sky::texture_of(rdram, sky.header, tile / LAMBO_SKY_TILES, tile % LAMBO_SKY_TILES);
            if (!image) return {};
            for (std::uint32_t offset = 0; offset < 4096; offset += 260) sky.sum = sky.sum * 31 + word(rdram, image + offset / 4 * 4);
        }
    }
    Sky above = sky;
    sky.picture = picture(mix.below);
    above.picture = picture(mix.above);
    const int step = int(std::lround(mix.share * 32));
    static Sky drawn, drawn_above;
    static int drawn_step = 0;
    static std::shared_ptr<const Panorama> panorama;
    if (!panorama || !(sky == drawn) || step != drawn_step || (step > 0 && !(above == drawn_above))) {
        // A race that starts or a sky that is loaded, not one that changes with the time of day.
        if (!panorama || sky.header != drawn.header || sky.track != drawn.track || sky.sum != drawn.sum) outdoors.fill(1.0f);
        drawn = sky;
        drawn_above = above;
        drawn_step = step;
        panorama = step < 32 ? panorama_of(rdram, sky) : panorama_of(rdram, above);
        if (step > 0 && step < 32) {
            auto mixed = std::make_shared<Panorama>(*panorama);
            const std::shared_ptr<const Panorama> over = panorama_of(rdram, above);
            for (std::size_t i = 0; i < mixed->pixels.size(); ++i)
                mixed->pixels[i] = std::uint8_t((mixed->pixels[i] * (32 - step) + over->pixels[i] * step) / 32);
            panorama = mixed;
        }
    }

    auto scene = std::make_shared<Scene>();
    scene->panorama = panorama;
    // Where the sky shows the sun: lambo_sky_sun_line has the evidence for the heading.
    const double heading = half(rdram, 0x800A2FB8u) * kSkyPi / 180.0;
    const SkyVector sun = lambo_sky_normal({kSkyRadius * std::sin(heading), kSkySunHeight * lambo::weather::sun_height(now.state), kSkyRadius * std::cos(heading)});
    for (int axis = 0; axis < 3; ++axis) scene->sun[axis] = float(sun[axis]);
    const bool rainy = sky.picture == kSoftRain || sky.picture == kRetroRain;
    scene->sun_light = rainy ? 0.0f : 1.0f - now.state.dark;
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
