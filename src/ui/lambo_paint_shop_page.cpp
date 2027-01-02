#include "lambo_paint_shop_page.h"

#include <optional>

#include "lambo_config.h"
#include "lambo_paint_shop_view.h"
#include "lambo_prompts.h"
#include "lambo_showroom.h"

#include "recompui/config.h"
#include "recompui/recompui.h"
#include "core/ui_context.h"
#include "util/file.h"

namespace lambo::ui {
namespace {

struct Page {
    recompui::ContextId context = recompui::ContextId::null();
    std::optional<PaintShopView> view;
};

std::optional<Page> page;
std::optional<QuickRaceFrom> requested;
QuickRaceFrom opened_from = QuickRaceFrom::Launcher;

void create() {
    page.emplace();
    page->context = recompui::create_context(recompui::file::get_asset_path("paint_shop.rml"));
    page->context.set_captures_input(true);
    page->context.set_captures_mouse(true);
    page->context.open();
    page->view.emplace(page->context.get_document());
    page->context.close();
}

} // namespace

void open_paint_shop(QuickRaceFrom from) { requested = from; }

void tick_paint_shop() {
    const bool opening = requested.has_value();
    if (opening) {
        opened_from = *requested;
        requested.reset();
        if (!page) create();
    }
    if (!page) return;
    const bool shown = recompui::is_context_shown(page->context);
    if (!opening && !shown) return;

    const showroom::Snapshot room = showroom::latest();
    const bool over_car = opened_from == QuickRaceFrom::Settings && showroom::active() && room.valid;
    page->context.open();
    if (opening) page->view->open(paint_shop::garage(), over_car ? room.category : 0);
    page->view->update(page->context.get_document()->GetContext()->GetDimensions(), quick_race_prompts(0), over_car,
        config::choice(config::Choice::CarReflections) != 0);
    // At once, so that the car on the screen follows.
    paint_shop::set_garage(page->view->garage());
    const bool back = page->view->take_back();
    page->context.close();
    if (!shown) recompui::show_context(page->context, "");

    if (!back) return;
    recompui::hide_context(page->context);
    // Escape has already opened the settings menu while the game runs.
    if (opened_from == QuickRaceFrom::Settings && !recompui::is_context_shown(recompui::config::get_config_context_id()))
        recompui::config::open();
}

// The frontend destroys every context.
void shutdown_paint_shop() {
    page.reset();
    requested.reset();
}

} // namespace lambo::ui
