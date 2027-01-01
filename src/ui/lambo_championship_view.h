#pragma once
// Fills assets/frontend/championship.rml: the page that builds a championship, and the
// standings between its rounds. Like lambo_quick_race_view.h it needs only RmlUi.
#include <RmlUi/Core.h>

#include <memory>
#include <string>

#include "lambo_championship.h"
#include "lambo_prompt.h"

namespace lambo::ui {

enum class ChampionshipAction { None, Begin, NextRound, Back }; // Begin: a new season of plan()

class ChampionshipView {
public:
    explicit ChampionshipView(Rml::ElementDocument* document);
    ~ChampionshipView();
    // The page is about to be shown: the standings of a season that has begun, or the plan.
    void open(const championship::Season& season, const championship::Choices& choices, const std::string& player);
    void update(Rml::Vector2i window, const QuickRacePrompts& prompts);
    // What the player decided since the last call. The document must not be hidden while
    // it handles an event, so the owner asks later.
    ChampionshipAction take_action();
    const championship::Plan& plan() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lambo::ui
