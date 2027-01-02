#ifndef LAMBO_LAUNCHER_MENU_H
#define LAMBO_LAUNCHER_MENU_H

#include <array>
#include <functional>

namespace recompui { class LauncherMenu; }

namespace lambo::ui {

// Menu rows on the Paddock-split launcher: a brand rail carries
// identity and system state, numbered rows carry the actions. The row model and action policy
// compile without the RmlUi stack so host tests cover the native buttons.
enum class PaddockTarget { Play, QuickRace, Championship, PaintShop, Ghosts, Settings, Mods, Controls, Quit };

struct PaddockRow {
    const char* number;
    const char* title;
    const char* description;
    PaddockTarget target;
};

// Ordered row model for the Paddock menu. Kept inline in the header so the
// host test and the native builder share one table that cannot drift.
inline constexpr std::array<PaddockRow, 9> paddock_rows() {
    return {{
        {"01", "Start Engine", "Jump straight into the game", PaddockTarget::Play},
        {"02", "Quick race", "Choose a circuit, a car and the weather, and drive", PaddockTarget::QuickRace},
        {"03", "Championship", "Put your own season together, on any circuit", PaddockTarget::Championship},
        {"04", "Paint shop", "Give each car a colour, a finish and wheels of your own", PaddockTarget::PaintShop},
        {"05", "Ghosts", "Race your best laps, and trade them with friends", PaddockTarget::Ghosts},
        {"06", "Settings", "Tune graphics and driving", PaddockTarget::Settings},
        {"07", "Mods & texture packs", "Install, enable and order mods and texture packs", PaddockTarget::Mods},
        {"08", "Controls & players", "Remap inputs and assign up to four players", PaddockTarget::Controls},
        {"09", "Quit", "Exit the game", PaddockTarget::Quit},
    }};
}

enum class LauncherSettingsPage { Current, Mods, Controls };

// Host effects are supplied by the frontend adapter. Keep routing and the
// successful-Play gate here so tests exercise the same policy as the buttons.
// The adapter fills all callbacks before registering
// the buttons. Missing callbacks are a programming error, not disabled actions.
struct LauncherActions {
    std::function<bool()> request_play;
    std::function<void()> hide_launcher;
    std::function<void()> open_quick_race;
    std::function<void()> open_championship;
    std::function<void()> open_paint_shop;
    std::function<void()> open_ghosts;
    std::function<void(LauncherSettingsPage)> open_settings;
    std::function<void()> request_quit;
};

inline void activate_launcher(PaddockTarget target, const LauncherActions& actions) {
    switch (target) {
    case PaddockTarget::Play:
        if (actions.request_play()) actions.hide_launcher();
        break;
    case PaddockTarget::QuickRace:
        actions.open_quick_race();
        break;
    case PaddockTarget::Championship:
        actions.open_championship();
        break;
    case PaddockTarget::PaintShop:
        actions.open_paint_shop();
        break;
    case PaddockTarget::Ghosts:
        actions.open_ghosts();
        break;
    case PaddockTarget::Settings:
        actions.open_settings(LauncherSettingsPage::Current);
        break;
    case PaddockTarget::Mods:
        actions.open_settings(LauncherSettingsPage::Mods);
        break;
    case PaddockTarget::Controls:
        actions.open_settings(LauncherSettingsPage::Controls);
        break;
    case PaddockTarget::Quit:
        actions.request_quit();
        break;
    }
}

// Builds the paddock split: a brand rail beside numbered menu
// rows. It replaces the default launcher title and content; play/quit policy
// stays with the caller.
void build_paddock_launcher(recompui::LauncherMenu* menu, const LauncherActions& actions);

} // namespace lambo::ui

#endif
