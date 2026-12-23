// The visibility radius that the port gives guest/scene_builder.c.
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "lambo_config.h"

extern "C" float lambo_no_lod_radius(float authored, int circuit, int players);

static bool enabled = false;
static double distance_scale = 1.0;
namespace lambo::config {
bool no_lod() { return enabled; }
bool no_lod_circuit(int) { return false; }
double draw_distance(int) { return distance_scale; }
}

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    require(lambo_no_lod_radius(55000.0f, 0, 1) == 55000.0f, "off keeps the authored radius");
    require(lambo_no_lod_radius(1e9f, 4, 1) == 35000.0f,
            "a value that an older version left in a save state is not the authored one");
    enabled = true;
    distance_scale = 2.0;
    require(lambo_no_lod_radius(27500.0f, 4, 2) == 55000.0f, "the scale applies to the authored radius");
    distance_scale = 0.0;
    require(lambo_no_lod_radius(27500.0f, 4, 2) == 1e9f, "zero is unlimited");
    distance_scale = 1e6;
    require(lambo_no_lod_radius(27500.0f, 4, 2) == 1e9f, "a huge scale stops at unlimited");
    for (const auto& [circuit, players] : {std::pair{-1, 1}, {6, 1}, {0, -1}, {0, 5}})
        require(lambo_no_lod_radius(123.0f, circuit, players) == 123.0f, "outside the table the guest's value stands");
    std::cout << "PASS visibility radius\n";
}
