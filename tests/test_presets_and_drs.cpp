// Dynamic resolution (patch 0097) with made-up GPU times, and the place and text of the
// performance display. The presets themselves are in test_frontend_settings.cpp.
#include <cstdio>
#include <cstdlib>

#include "hle/rt64_dynamic_resolution.h"
#include "lambo_performance.h"

namespace {

void require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAILED: %s\n", message); std::exit(1); }
}

constexpr double kBudget = 1000.0 / 60;

// A graphics card that needs `cost` milliseconds at the original resolution for each pixel share.
struct Run {
    RT64::DynamicResolution drs;
    float maximum;
    std::uint32_t downsample = 1;
    int changes = 0;
    double load = 0;

    void frames(int count, double cost, double fixed = 0) {
        for (int i = 0; i < count; ++i) {
            const float scale = drs.select(maximum, downsample);
            require(scale <= maximum && scale >= std::min(maximum, 2.0f * float(downsample)), "the scale stays in its limits");
            require(std::fmod(scale, float(downsample)) == 0.0f, "supersampling divides the scale");
            const double ms = cost * scale * scale + fixed;
            load = ms / kBudget;
            drs.report(ms, kBudget, downsample);
            changes += drs.scale != scale;
        }
    }
};

void series() {
    Run run{{}, 6};
    run.frames(200, 0.2);
    require(run.drs.scale == 6 && run.changes == 0, "a fast card keeps the chosen resolution");
    // Spike: one very slow picture.
    run.frames(1, 40);
    run.frames(200, 0.2);
    require(run.changes == 0, "one slow picture changes nothing");
    // Steady: too slow for the chosen resolution.
    run.frames(30, 0.6);
    require(run.drs.scale < 6, "a slow card gets a lower resolution within a second");
    run.frames(200, 0.6);
    require(run.load < 0.85 && run.drs.scale == 4, "the lower resolution fits the budget");
    const int settled = run.changes;
    run.frames(2000, 0.6);
    require(run.changes == settled, "a steady load gives a steady picture");
    // Low load: it goes back, one step at a time.
    run.frames(80, 0.2);
    require(run.drs.scale == 5, "a low load raises it by one step");
    run.frames(200, 0.2);
    require(run.drs.scale == 6, "and at last to the chosen resolution");
}

void never_swings() {
    for (float maximum : {1.0f, 2.0f, 3.0f, 5.0f, 9.0f}) {
        for (double cost = 0.02; cost < 20; cost *= 1.17) {
            for (double fixed : {0.0, 6.0}) {
                Run run{{}, maximum};
                run.frames(1200, cost, fixed);
                const int before = run.changes;
                run.frames(2400, cost, fixed);
                require(run.changes == before, "no load makes the resolution swing");
                require(run.load < 0.86 || run.drs.scale == std::min(maximum, 2.0f), "it does all it can");
            }
        }
    }
    Run supersampled{{}, 8, 2};
    supersampled.frames(400, 1.0);
    require(supersampled.drs.scale == 4, "supersampling keeps twice the original");
    Run changed{{}, 4};
    changed.frames(100, 5);
    changed.maximum = 7;
    require(changed.drs.select(7, 1) == 7, "a new choice starts at that choice");
    Run factor{{}, 8};
    factor.frames(100, 1.5);
    require(factor.drs.scale < 8, "it is below the maximum");
    require(factor.drs.select(8, 4) == 8, "new supersampling starts at the maximum too");
    changed.drs.report(0, kBudget, 1);
    changed.drs.report(5, 0, 1);
    require(changed.drs.busyCount == 0, "a missing time is no time");
}

using lambo::performance::Box;
bool apart(const Box& a, const Box& b) { return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top; }

void places() {
    struct Window { int width, height; };
    for (const Window window : {Window{1280, 720}, {1920, 1080}, {3440, 1440}, {1440, 1080}, {640, 480}}) {
        const double wide = 1080.0 * window.width / window.height;
        // The race HUD in the same units, measured in a 16:9 picture. It is never wider than 16:9.
        const double side = std::max((wide - 1920) / 2, 0.0);
        const Box times{side, 90, wide - side, 330}, map{side, 690, side + 380, 1050}, dial{wide - side - 460, 690, wide - side, 1050};
        const Box notice{wide - 32 - 560, 32, wide - 32, 180};
        for (int mode : {lambo::performance::FpsOnly, lambo::performance::Detailed}) {
            const Box box = lambo::performance::place(mode, wide);
            require(box.left >= 0 && box.right <= wide && box.top > 0 && box.bottom <= 1080, "the display is inside the window");
            for (const Box& other : {times, map, dial, notice}) require(apart(box, other), "the display covers no part of the HUD");
        }
    }
    const auto early = lambo::performance::describe({}, 2);
    require(early[0] == "-- FPS" && early[1].empty() && early[2].empty(), "no numbers before the first are measured");
    const lambo::performance::Sample sample{119.6, 30.1, 1.26, 3.44, 2560, 1440, 6, "Vulkan"};
    const auto off = describe(sample, 0), fps = describe(sample, 1), all = describe(sample, 2);
    require(off[0].empty() && fps[0] == "120 FPS" && fps[1].empty() && fps[2].empty(), "the short text");
    require(all[0].starts_with("120 FPS") && all[0].ends_with("Game 30 Hz") && all[1].starts_with("CPU 1.3 ms") &&
            all[1].ends_with("GPU 3.4 ms") && all[2].starts_with("2560 x 1440 (6x)") && all[2].ends_with("Vulkan"), "the detailed text");
}

} // namespace

int main() {
    series();
    never_swings();
    places();
    std::puts("dynamic resolution and performance display tests passed");
}
