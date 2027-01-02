#pragma once
// Fills assets/frontend/paint_shop.rml: the paint of each car. Like lambo_quick_race_view.h
// it needs only RmlUi.
#include <RmlUi/Core.h>

#include <memory>

#include "lambo_paint_shop.h"
#include "lambo_prompt.h"

namespace lambo::ui {

class PaintShopView {
public:
    explicit PaintShopView(Rml::ElementDocument* document);
    ~PaintShopView();
    void open(const paint_shop::Garage& garage, int car); // a category
    // over_car: the car stands behind the page, which then leaves room for it.
    void update(Rml::Vector2i window, const QuickRacePrompts& prompts, bool over_car, bool reflections);
    const paint_shop::Garage& garage() const;
    bool take_back();           // true once, when the player leaves
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lambo::ui
