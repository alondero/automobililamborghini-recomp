#include "lambo_championship_page.h"

#include <optional>

#include "lambo_championship_view.h"
#include "lambo_player_name.h"
#include "lambo_prompts.h"

#include "recompui/config.h"
#include "recompui/recompui.h"
#include "core/ui_context.h"
#include "util/file.h"

namespace lambo::ui {
namespace {

struct Page {
    recompui::ContextId context = recompui::ContextId::null();
    std::optional<ChampionshipView> view;
};

std::optional<Page> page;
std::optional<QuickRaceFrom> requested;
std::optional<QuickRaceFrom> opened_from; // nothing when the page came by itself

void create() {
    page.emplace();
    page->context = recompui::create_context(recompui::file::get_asset_path("championship.rml"));
    page->context.set_captures_input(true);
    page->context.set_captures_mouse(true);
    page->context.open();
    page->view.emplace(page->context.get_document());
    page->context.close();
}

} // namespace

void open_championship(QuickRaceFrom from) { requested = from; }

void tick_championship(const std::function<bool()>& ensure_game) {
    const bool round_done = championship::take_finished_round();
    const bool opening = requested.has_value() || round_done;
    if (opening) {
        opened_from = requested;
        requested.reset();
        if (!page) create();
    }
    if (!page) return;
    const bool shown = recompui::is_context_shown(page->context);
    if (!opening && !shown) return;

    page->context.open();
    if (opening) page->view->open(championship::season(), championship::choices(), lambo::player::saved_name());
    page->view->update(page->context.get_document()->GetContext()->GetDimensions(), quick_race_prompts(0));
    const ChampionshipAction action = page->view->take_action();
    page->context.close();
    if (!shown) recompui::show_context(page->context, "");

    if ((action == ChampionshipAction::Begin || action == ChampionshipAction::NextRound) && ensure_game()) {
        if (action == ChampionshipAction::Begin) championship::begin(page->view->plan());
        if (championship::start_round()) recompui::hide_all_contexts();
    } else if (action == ChampionshipAction::Back) {
        recompui::hide_context(page->context);
        // Escape has already opened the settings menu while the game runs.
        if (opened_from == QuickRaceFrom::Settings && !recompui::is_context_shown(recompui::config::get_config_context_id()))
            recompui::config::open();
    }
}

// The frontend destroys every context.
void shutdown_championship() {
    page.reset();
    requested.reset();
}

} // namespace lambo::ui
