// The sky ring against the guest's own heading and the world's projection.
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

#include "render/rt64_backdrop_projection.h"
#include "lambo_sky_panorama.h"

int main() {
    // guest/sky.c turns the camera's bearing into panorama units: 360 less the
    // bearing, times the ROM's 2.8444. The ring must show the same artwork ahead.
    for (double bearing = 0.25; bearing < 360.0; bearing += 0.25) {
        const double units = (360.0 - bearing) * 2.8444;
        const SkyVector ahead = lambo_sky_normal(lambo_sky_ring(units, 0.0));
        const double angle = bearing * kSkyPi / 180.0;
        if (lambo_sky_angle(ahead, {std::sin(angle), 0.0, std::cos(angle)}) > 0.0002) {
            std::cerr << "The ring does not face the guest's heading at " << bearing << '\n';
            return EXIT_FAILURE;
        }
    }
    // A unit of artwork must cover the same angle across and up at the horizon.
    const SkyVector middle = lambo_sky_ring(0.0, 0.0), across = lambo_sky_ring(1.0, 0.0), up = lambo_sky_ring(0.0, 1.0);
    const double ratio = lambo_sky_angle(lambo_sky_normal(middle), lambo_sky_normal(across)) /
                         lambo_sky_angle(lambo_sky_normal(middle), lambo_sky_normal(up));
    if (std::abs(ratio - 1.0) > 0.0001) {
        std::cerr << "The artwork is stretched " << ratio << " times\n";
        return EXIT_FAILURE;
    }
    // The renderer widens the sky's projection as it widens the world's, and leaves
    // the height alone.
    for (double aspect : {4.0 / 3.0, 16.0 / 9.0, 32.0 / 9.0, 8.0}) {
        std::array<std::array<double, 4>, 4> sky{};
        sky[0][0] = 2.0;
        sky[1][1] = 2.5;
        sky[2][3] = -1.0;
        const double wider = aspect / (4.0 / 3.0);
        RT64::adjustBackdropProjection(sky, static_cast<float>(wider), 1.0f);
        if (std::abs(sky[0][0] - 2.0 / wider) > 1e-6 || sky[1][1] != 2.5 || sky[2][3] != -1.0) {
            std::cerr << "The sky and the world use different projections at aspect " << aspect << '\n';
            return EXIT_FAILURE;
        }
    }
    std::cout << "Sky heading, proportions and projection passed\n";
}
