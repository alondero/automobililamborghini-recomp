// What the performance display shows, and where. The numbers come from the renderer
// (patch 0097); the display itself is src/ui/lambo_perf_overlay.cpp.
#pragma once
#include <array>
#include <cstdio>
#include <string>

namespace lambo::performance {

struct Sample {
    double pictures = 0; // shown each second
    double game = 0;     // updates of the game each second
    double cpu_ms = 0, gpu_ms = 0; // for one picture
    int width = 0, height = 0; // drawn, before it is fitted to the window
    double scale = 0;          // of the original resolution
    const char* backend = "";
};

// The renderer's last half second. Any thread.
Sample latest();

enum Mode { Off, FpsOnly, Detailed }; // the choices of performance_overlay

// Spaces that the text layout keeps.
#define LAMBO_GAP "\u00a0\u00a0 \u00a0"
using Text = std::array<std::string, 3>; // lines
inline Text describe(const Sample& s, int mode) {
    char line[128];
    Text text;
    if (mode == Off) return text;
    if (s.pictures > 0) std::snprintf(line, sizeof line, "%.0f FPS", s.pictures);
    else std::snprintf(line, sizeof line, "-- FPS"); // before the first half second ends
    text[0] = line;
    if (mode != Detailed || !(s.pictures > 0)) return text;
    std::snprintf(line, sizeof line, LAMBO_GAP "Game %.0f Hz", s.game);
    text[0] += line;
    std::snprintf(line, sizeof line, "CPU %.1f ms" LAMBO_GAP "GPU %.1f ms", s.cpu_ms, s.gpu_ms);
    text[1] = line;
    std::snprintf(line, sizeof line, "%d x %d (%.0fx)" LAMBO_GAP "%s", s.width, s.height, s.scale, s.backend);
    text[2] = line;
    return text;
}
#undef LAMBO_GAP

// The frontend's unit is 1/1080 of the window's height.
struct Box { double left, top, right, bottom; };
struct Size { double width, height; };
inline constexpr double kUnits = 1080, kBottomGap = 14;
constexpr Size card(int mode) { return mode == Detailed ? Size{360, 96} : Size{150, 40}; }

// In the middle of the lower edge, between the map and the speedometer: the one place that
// the race HUD leaves free at every width.
constexpr Box place(int mode, double units_wide) {
    const Size size = card(mode);
    const double left = (units_wide - size.width) / 2;
    return {left, kUnits - kBottomGap - size.height, left + size.width, kUnits - kBottomGap};
}

} // namespace lambo::performance
