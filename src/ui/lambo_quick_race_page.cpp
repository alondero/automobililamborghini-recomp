#include "lambo_quick_race_page.h"

#include <optional>

#include "lambo_quick_race_view.h"

#include "recompui/config.h"
#include "recompui/recompui.h"
#include "core/ui_context.h"
#include "util/file.h"

namespace lambo::ui {
namespace {

struct Page {
    recompui::ContextId context = recompui::ContextId::null();
    std::optional<QuickRaceView> view;
};

std::optional<Page> page;
std::optional<QuickRaceFrom> requested;
QuickRaceFrom opened_from = QuickRaceFrom::Launcher;

void create() {
    page.emplace();
    page->context = recompui::create_context(recompui::file::get_asset_path("quick_race.rml"));
    page->context.set_captures_input(true);
    page->context.set_captures_mouse(true);
    page->context.open();
    page->view.emplace(page->context.get_document());
    page->context.close();
}

} // namespace

void open_quick_race(QuickRaceFrom from) { requested = from; }

void tick_quick_race(const std::function<bool()>& ensure_game) {
    if (const std::string notice = quick_race::take_notice(); !notice.empty())
        recompui::open_notification("Quick race", notice);
    const bool opening = requested.has_value();
    if (opening) {
        opened_from = *requested;
        requested.reset();
        if (!page) create();
    }
    if (!page) return;
    const bool shown = recompui::is_context_shown(page->context);
    if (!opening && !shown) return;

    page->context.open();
    if (opening) page->view->open(quick_race::limits());
#if defined(__ANDROID__)
    const bool keyboard = false;
#else
    const bool keyboard = !recompui::get_cont_active();
#endif
    page->view->update(page->context.get_document()->GetContext()->GetDimensions(), keyboard);
    const QuickRaceAction action = page->view->take_action();
    page->context.close();
    if (!shown) recompui::show_context(page->context, "");

    if (action == QuickRaceAction::Start && ensure_game()) {
        quick_race::start(page->view->request());
        recompui::hide_all_contexts();
    } else if (action == QuickRaceAction::Back) {
        recompui::hide_context(page->context);
        // Escape has already opened the settings menu while the game runs.
        if (opened_from == QuickRaceFrom::Settings && !recompui::is_context_shown(recompui::config::get_config_context_id()))
            recompui::config::open();
    }
}

// The frontend destroys every context.
void shutdown_quick_race() {
    page.reset();
    requested.reset();
}

} // namespace lambo::ui
