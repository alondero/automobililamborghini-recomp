#pragma once
// Fills assets/frontend/showroom.rml. It needs RmlUi and nothing of the frontend or the
// renderer, so tests can lay out the shipped document.
#include <RmlUi/Core.h>

#include <memory>

#include "lambo_prompt.h"
#include "lambo_showroom.h"

namespace lambo::ui {

// What the car behind the game's model is. The game drives all of them the same way.
struct CarBadges { const char* engine; const char* place; const char* drive; };
const CarBadges* car_badges(int category);
// The share of a bar: a quarter for the lowest of the eight cars, all of it for the best.
enum class CarBar { Power, Torque, Speed, Sprint };
float car_bar(int category, CarBar bar, int difficulty);

class ShowroomView {
public:
    explicit ShowroomView(Rml::ElementDocument* document);
    ~ShowroomView();
    // picture_aspect as in RaceHudOptions. `seconds` since the last call moves the bars.
    void update(const showroom::Snapshot& snapshot, const ShowroomPrompts& prompts,
                float picture_aspect, Rml::Vector2i window, double seconds);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lambo::ui
