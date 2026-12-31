#pragma once

#include <cstdint>
#include <vector>

// The rear-view mirror of guest/mirror_view.c: its place on the screen, its frame and
// the renderer's part of the view. Game thread only. docs/rear-view-mirror.md
namespace lambo::mirror {

// True while the guest builds the mirror's view.
bool drawing();
// The lower edge of the mirror in the last frame, as a share of the picture's height,
// and 0 without one. Any thread.
float shown_bottom();

// Pixels of the original 320 by 240 picture.
struct Glass {
    int left, top, width, height;
    bool operator==(const Glass&) const = default;
};
Glass place(bool original_hud, bool arcade);
float bottom_share(const Glass& glass);     // with its frame

struct Corner { float x, y; std::uint32_t rgba; };
// Four corners for each piece: the tint and the shade over the glass, then a frame that
// covers the glass's square corners, and a soft shadow around it.
constexpr int kArc = 7;                     // points on each rounded corner
constexpr int kFramePieces = 1 + 4 * 4 * kArc;
std::vector<Corner> frame_mesh(const Glass& glass);

} // namespace lambo::mirror

extern "C" void lambo_mirror_frame(void);   // before the views of a frame
extern "C" void lambo_mirror_begin(std::uint8_t* rdram);
extern "C" void lambo_mirror_end(std::uint8_t* rdram);
