#pragma once
// Fills assets/frontend/race_hud.rml from race snapshots. It needs RmlUi and nothing of
// the frontend or the renderer, so tests can lay out the shipped document.
#include <RmlUi/Core.h>

#include <memory>

#include "lambo_prompt.h"
#include "lambo_race_snapshot.h"
#include "../guest/hud_style.h"

namespace lambo::ui {

struct RaceHudOptions {
    hud_style style = HUD_STYLE_MODERN;
    float picture_aspect = 0; // of the game's picture in the window; 0 fills the window
    float mirror_bottom = 0;  // of the rear-view mirror, as a share of the picture's height; 0 without one
    bool tires = false;       // the game's Tyre Display setting; Modern always has them
    // Finished per-player pit prompts; empty uses the words without a device name.
    std::array<PitPrompts, race::kPlayers> pit{};
};

class RaceHudView {
public:
    explicit RaceHudView(Rml::ElementDocument* document); // of race_hud.rml
    ~RaceHudView();
    // `seconds` since the last call moves the needles and the dots between two updates.
    void update(const race::Snapshot& snapshot, const RaceHudOptions& options, Rml::Vector2i window, double seconds);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lambo::ui
