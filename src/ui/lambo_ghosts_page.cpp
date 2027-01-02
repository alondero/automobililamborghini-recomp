#include "lambo_ghosts_page.h"

#include <mutex>
#include <optional>
#include <system_error>

#include "lambo_config.h"
#include "lambo_ghosts_view.h"
#include "lambo_prompts.h"

#include "recompui/config.h"
#include "recompui/recompui.h"
#include "core/ui_context.h"
#include "util/file.h"
#if !defined(__ANDROID__)
#include "nfd.h"
#endif

namespace lambo::ui {
namespace {

struct Page {
    recompui::ContextId context = recompui::ContextId::null();
    std::optional<GhostsView> view;
};

std::optional<Page> page;
std::optional<QuickRaceFrom> requested;
QuickRaceFrom opened_from = QuickRaceFrom::Launcher;

// A file that the player picked. On a Mac the picker answers on another thread, later.
std::mutex mutex;
std::optional<std::filesystem::path> to_import;
std::string news;

void tell(std::string text) {
    std::lock_guard lock(mutex);
    news = std::move(text);
}

void create() {
    page.emplace();
    page->context = recompui::create_context(recompui::file::get_asset_path("ghosts.rml"));
    page->context.set_captures_input(true);
    page->context.set_captures_mouse(true);
    page->context.open();
    page->view.emplace(page->context.get_document());
    page->context.close();
}

GhostShelf shelf() {
    ghost::finish_saving();
    GhostShelf out;
    out.items = ghost::list(ghost::folder());
    for (const ghost::Item& item : out.items)
        if (const std::string key = course::text(item.header.course); !out.chosen.contains(key)) out.chosen[key] = ghost::chosen(ghost::folder(), item.header.course);
    out.setting = config::choice(config::Choice::TimeTrialGhost);
    for (const char* name : config::choice_names(config::Choice::TimeTrialGhost)) out.settings.emplace_back(name);
#if defined(__ANDROID__)
    out.files = false;
#endif
    return out;
}

void set_setting(int value) {
    config::set_choice(config::Choice::TimeTrialGhost, value);
}

std::string choose(const ghost::Item& item) {
    const std::string name = item.path.filename().string();
    const bool again = config::choice(config::Choice::TimeTrialGhost) == 2 && ghost::chosen(ghost::folder(), item.header.course) == name;
    if (const std::string problem = ghost::choose(ghost::folder(), item.header.course, again ? "" : name); !problem.empty()) return "Not saved: " + problem;
    set_setting(again ? 1 : 2);
    return again ? "Your best lap drives in the next Time Trial." : "This lap drives in the next Time Trial on this course.";
}

void pick_import() {
    recompui::file::open_file_dialog([](bool picked, const std::filesystem::path& path) {
        std::lock_guard lock(mutex);
        if (picked) to_import = path;
    });
}

void pick_export(const ghost::Item& item) {
#if !defined(__ANDROID__)
    const auto run = [from = item.path] {
        nfdu8char_t* chosen = nullptr;
        constexpr nfdu8filteritem_t filters[] = {{"Ghost", "ghost"}};
        const std::u8string name = from.filename().u8string();
        const auto result = NFD_SaveDialogU8(&chosen, filters, 1, nullptr, reinterpret_cast<const char*>(name.c_str()));
        if (result == NFD_CANCEL) return;
        if (result != NFD_OKAY) return tell("The file picker could not open.");
        const std::filesystem::path to(std::u8string(reinterpret_cast<const char8_t*>(chosen)));
        NFD_FreePathU8(chosen);
        std::error_code error;
        std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, error);
        tell(error ? "The file could not be written." : "Exported. Your friends can import this file.");
    };
#if defined(__APPLE__)
    recompui::file::apple::dispatch_on_ui_thread(run);
#else
    run();
#endif
#else
    (void)item;
#endif
}

std::string remove(const ghost::Item& item) {
    std::error_code error;
    std::filesystem::remove(item.path, error);
    return error ? "The file could not be deleted." : "Deleted.";
}

} // namespace

void open_ghosts(QuickRaceFrom from) { requested = from; }

void tick_ghosts() {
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
    if (opening) page->view->open(shelf());
    page->view->update(page->context.get_document()->GetContext()->GetDimensions(), quick_race_prompts(0));
    const GhostsAction action = page->view->take_action();
    const std::optional<ghost::Item> item = page->view->item() ? std::optional(*page->view->item()) : std::nullopt;
    std::string message;
    bool changed = false;
    switch (action) {
    case GhostsAction::Setting: set_setting(page->view->setting()); break;
    case GhostsAction::Choose: if (item) { message = choose(*item); changed = true; } break;
    case GhostsAction::Delete: if (item) { message = remove(*item); changed = true; } break;
    case GhostsAction::Import: pick_import(); break;
    case GhostsAction::Export: if (item) pick_export(*item); break;
    default: break;
    }
    std::optional<std::filesystem::path> file;
    {
        std::lock_guard lock(mutex);
        file = std::exchange(to_import, std::nullopt);
        if (std::string text = std::exchange(news, {}); !text.empty()) { message = std::move(text); changed = true; }
    }
    if (file) {
        std::filesystem::path path;
        const std::string problem = ghost::import(ghost::folder(), *file, path);
        message = problem.empty() ? "Imported. Choose it to race against it." : problem;
        changed = true;
    }
    if (changed) page->view->refresh(shelf(), message);
    page->context.close();
    if (!shown) recompui::show_context(page->context, "");

    if (action == GhostsAction::Back) {
        recompui::hide_context(page->context);
        // Escape has already opened the settings menu while the game runs.
        if (opened_from == QuickRaceFrom::Settings && !recompui::is_context_shown(recompui::config::get_config_context_id()))
            recompui::config::open();
    }
}

// The frontend destroys every context.
void shutdown_ghosts() {
    page.reset();
    requested.reset();
}

} // namespace lambo::ui
