#pragma once
// Fills assets/frontend/ghosts.rml: the laps that can drive in a time trial, by course.
// Like lambo_quick_race_view.h it needs only RmlUi.
#include <RmlUi/Core.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "lambo_ghost.h"
#include "lambo_prompt.h"

namespace lambo::ui {

struct GhostShelf {
    std::vector<ghost::Item> items;             // as ghost::list() gives them
    std::map<std::string, std::string> chosen;  // file name by course::text()
    int setting = 0;                            // of Choice::TimeTrialGhost
    std::vector<std::string> settings;          // its names
    bool files = true;                          // a picker for files exists on this system
};

// Choose: the lap is now the chosen one of its course, or no longer.
enum class GhostsAction { None, Setting, Choose, Import, Export, Delete, Back };

class GhostsView {
public:
    explicit GhostsView(Rml::ElementDocument* document);
    ~GhostsView();
    void open(GhostShelf shelf);
    // After an action: what there is now, and a sentence about it. Stays at its place.
    void refresh(GhostShelf shelf, const std::string& message);
    void update(Rml::Vector2i window, const QuickRacePrompts& prompts);
    // What the player decided since the last call. The document must not be hidden while
    // it handles an event, so the owner asks later.
    GhostsAction take_action();
    int setting() const;
    const ghost::Item* item() const;            // the lap that the action is about

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lambo::ui
