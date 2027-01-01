#pragma once
// Fills assets/frontend/quick_race.rml and takes its keys and clicks. It needs RmlUi and
// nothing of the frontend or the renderer, so tests can use the shipped document.
#include <RmlUi/Core.h>

#include <memory>

#include "lambo_prompt.h"
#include "lambo_quick_race.h"

namespace lambo::ui {

enum class QuickRaceAction { None, Start, Back };

class QuickRaceView {
public:
    explicit QuickRaceView(Rml::ElementDocument* document);
    ~QuickRaceView();
    // The page is about to be shown.
    void open(const quick_race::Limits& limits);
    void update(Rml::Vector2i window, const QuickRacePrompts& prompts);
    // What the player decided since the last call. The document must not be hidden while
    // it handles an event, so the owner asks later.
    QuickRaceAction take_action();
    quick_race::Request request() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lambo::ui
