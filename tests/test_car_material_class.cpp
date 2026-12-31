// Which draws of a race reflect, and the picture that they mirror. The draws below are the
// ones RT64 reported for a race on Circuit 1; docs/car-reflections.md has the evidence.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "lambo_car_paint.h"
#include "lambo_config.h"
#include "lambo_night.h"
#include "lambo_rain.h"
#include "lambo_scene_effects.h"
#include "lambo_sky_art.h"
#include "lambo_sky_panorama.h"
#include "lambo_weather.h"
#include "lambo_wdc_track.h"

using namespace lambo::paint;

// The rest of the port. No test here has a guest.
int lambo::config::choice(Choice) { return 0; }
std::uint32_t lambo::wdc::active_sky(std::uint8_t*) { return 0; }
std::uint32_t lambo::night::sky_color(int, int, int) { return 0; }
std::uint16_t lambo::rain::cloud_pixel(int, int, bool) { return 0; }
std::uint32_t lambo::rain::cloud_color(int, int) { return 0; }
extern "C" unsigned lambo_rain_style(std::uint8_t*) { return 0; }
lambo::weather::Now lambo::weather::now(std::uint8_t*) { return {}; }
std::uint32_t lambo::sky::texture_of(std::uint8_t*, std::uint32_t, int, int) { return 0; }
lambo::sky::Color lambo::sky::circuit_color(std::uint8_t*, std::uint32_t, int, double, double) { return {}; }
lambo::sky::Color lambo::sky::sunset_color(std::uint8_t*, std::uint32_t, int, double, double) { return {}; }

static void require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAILED: %s\n", message); std::exit(1); }
}

static void classes() {
    constexpr std::uint32_t kLit = 0x00832205u, kPaint[] = {0xFC127FFFu, 0xFFFFF238u};
    // Every view of a split screen, every object, every detail level and car: the class never
    // depends on the number of faces, which is all that differs between the models.
    for (std::uint32_t view = 0; view < 4; ++view) {
        for (std::uint32_t object = 0; object < 64; ++object) {
            const std::uint32_t car = kCarGroup | view << 16 | object;
            for (std::uint32_t faces : {4u, 8u, 18u, 28u, 62u, 200u}) {
                const Draw body{car, 0, faces, 0xC8112230u, kPaint[0], kPaint[1], kLit};
                require(classify(body) == CarSurfaceClass::CarBodyPaint, "the body is paint");
                for (std::uint32_t wheel = 1; wheel <= 4; ++wheel) {
                    Draw draw = body;
                    draw.order = wheel;
                    require(classify(draw) == CarSurfaceClass::CarChromeWheel, "the parts are wheels");
                }
                Draw beyond = body;
                beyond.order = 5;
                require(classify(beyond) == CarSurfaceClass::None, "a car has four wheels");
                Draw shadow = body;
                shadow.geometry = 0x00812005u;
                require(classify(shadow) == CarSurfaceClass::None, "an unlit draw of the car has no reflections");
                Draw scenery = body;
                scenery.matrix_id &= ~0x80000u;
                require(classify(scenery) == CarSurfaceClass::None, "other objects have none");
                Draw lamp = scenery;
                lamp.matrix_id |= lambo::scene::kEmissiveGroup;
                require(classify(lamp) == CarSurfaceClass::None, "a brake lamp has none");
            }
            const Draw glass{car, 0, 20, 0x00504A50u, 0xFC121824u, 0xFF33FFFFu, 0x00822205u};
            require(classify(glass) == CarSurfaceClass::CarGlass, "the windows are glass");
            require((car & lambo::scene::kEmissiveGroupMask) != lambo::scene::kEmissiveGroup, "a car is not a lamp");
        }
    }
    // The HUD, the sky and the track have RT64's automatic group, or none.
    for (std::uint32_t id : {0u, 0xFFFFFFFFu, 0x00080001u, 0x20080001u, 0x10000001u})
        require(classify({id, 0, 20, 0x00504A50u, 0xFC121824u, 0xFF33FFFFu, kLit}) == CarSurfaceClass::None, "a draw without a car's group has none");
}

static int light(const Panorama& picture, const std::array<double, 3>& direction) {
    const double turn = std::atan2(-direction[0], direction[2]) / (2 * kSkyPi), down = std::acos(direction[1]) / kSkyPi;
    const int x = int((turn - std::floor(turn)) * Panorama::kWidth) % Panorama::kWidth, y = std::min(int(down * Panorama::kHeight), Panorama::kHeight - 1);
    return picture.pixels[(std::size_t(y) * Panorama::kWidth + x) * 4];
}

static void panorama() {
    // One bright tile, the third. The picture must show it where the sky's own ring puts it.
    const Panorama picture = make_panorama([](double units, double height) -> Color {
        require(units >= 0 && units < 1024 && std::abs(height) < 128, "the artwork is asked for inside its limits");
        const float value = units >= 256 && units < 384 ? 1.0f : 0.1f;
        return {value, value, value};
    });
    require(picture.pixels.size() == std::size_t(Panorama::kWidth) * Panorama::kHeight * 4, "size");
    require(light(picture, lambo_sky_normal(lambo_sky_ring(320, 40))) > 240, "the bright tile is where the sky shows it");
    require(light(picture, lambo_sky_normal(lambo_sky_ring(320, 1000))) > 240, "its upper edge goes on to the top");
    require(light(picture, lambo_sky_normal(lambo_sky_ring(100, 40))) < 40, "the next tiles are dark");
    require(light(picture, lambo_sky_normal(lambo_sky_ring(320, -100))) < 100, "the road below hides the sky");
}

int main() {
    classes();
    panorama();
    std::puts("car material tests passed");
}
