#pragma once
// Fills assets/frontend/replay.rml. It needs RmlUi and nothing of the frontend or the
// renderer, so tests can lay out the shipped document. docs/ghosts-and-replay.md
#include <RmlUi/Core.h>

#include <memory>

#include "lambo_prompt.h"
#include "lambo_replay_viewer.h"

namespace lambo::ui {

struct ReplayPrompts {
    Prompt play, back, camera, car, photo, skip, speed; // the replay; `play` also takes a picture, `photo` hides the panel
    Prompt look, move, distance, settings;              // the photo mode
};

class ReplayView {
public:
    explicit ReplayView(Rml::ElementDocument* document);
    ~ReplayView();
    void update(const viewer::Status& status, const ReplayPrompts& prompts, float picture_aspect, Rml::Vector2i window);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lambo::ui
