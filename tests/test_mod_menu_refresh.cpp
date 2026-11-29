// Exercise the production ModMenu refresh, selection and update methods without a renderer.
#include "librecomp/mods.hpp"
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace {
bool running = false;
int scans = 0, releases = 0, fetches = 0, deprecation_queries = 0;
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
}

namespace ultramodern {
bool is_game_started() { return running; }
}

namespace recomp::mods {
void scan_mods() { ++scans; }
std::vector<ModDetails> get_all_mod_details(const std::string&) { ++fetches; return {}; }
bool is_mod_auto_enabled(const std::string&) { return false; }
DeprecationStatus get_mod_deprecation_status(const std::string&) { return DeprecationStatus::Unknown; }
const recomp::config::ConfigSchema& get_mod_config_schema(const std::string&) {
    static const recomp::config::ConfigSchema schema{};
    return schema;
}
bool is_mod_deprecated(const std::string&, const recomp::Version& version) {
    require(version.major == 7, "deprecation query lost the selected mod's version");
    ++deprecation_queries;
    return false;
}
}

namespace recompui {
enum class EventType { Update };
struct Event { EventType type; };
void release_image(const std::string&) { ++releases; }
std::string generate_thumbnail_src_for_mod(const std::string&) { return {}; }
bool is_mod_enabled_or_auto(const std::string&) { return false; }
struct Button {
    bool enabled = false;
    void set_enabled(bool value) { enabled = value; }
};
struct Entry {
    bool selected = false;
    void set_selected(bool value) { selected = value; }
};
struct Panel {
    Button toggle;
    std::string displayed_name;
    Button* get_enable_toggle() { return &toggle; }
    void set_mod_details(const recomp::mods::ModDetails& details, const std::string&, bool, bool,
                         bool, bool, recomp::mods::DeprecationStatus) {
        displayed_name = details.display_name;
    }
    void set_builtin_mod_details(const recomp::mods::ModDetails& details, const std::function<void()>& create_controls) {
        displayed_name = details.display_name;
        create_controls();
    }
};
struct BuiltinMod {
    recomp::mods::ModDetails details;
    std::function<void()> create_controls;
};
struct ModMenu {
    Button install, refresh;
    Panel panel;
    Button *install_mods_button = &install, *refresh_button = &refresh;
    Panel* mod_details_panel = &panel;
    std::vector<recomp::mods::ModDetails> mod_details;
    std::vector<BuiltinMod> builtin_mods;
    std::vector<Entry*> mod_entry_buttons;
    std::vector<std::string> loaded_thumbnails = {"thumbnail"};
    std::string game_mod_id = "lamborghini";
    bool mods_dirty = false, mod_scan_queued = false;
    int active_mod_index = -1, rebuilds = 0;
    void refresh_mods(bool);
    void mod_selected(uint32_t);
    void process_event(const Event&);
    void create_mod_list() { ++rebuilds; }
};

#include "mod_menu_refresh_methods.inl"
}

int main() {
    using namespace recompui;
    ModMenu menu;
    running = true;
    menu.process_event({EventType::Update});
    require(menu.refresh.enabled, "Refresh is disabled during gameplay");
    require(!menu.install.enabled, "Installing mods during gameplay must stay disabled");
    menu.refresh_mods(true);
    require(scans == 1 && releases == 1 && fetches == 1 && menu.rebuilds == 1,
            "Refresh during gameplay must discover packages and rebuild the list");

    running = false;
    menu.process_event({EventType::Update});
    require(menu.refresh.enabled && menu.install.enabled,
            "Launcher controls must recover after a failed game start");
    menu.active_mod_index = 0;
    menu.refresh_mods(true);
    require(scans == 2 && fetches == 2 && releases == 2 && menu.rebuilds == 2,
            "Launcher refresh must rescan packages and rebuild the list");
    require(menu.active_mod_index == -1,
            "Removing the last mod must clear its selection before rebuilding");
    menu.process_event({EventType::Update}); // Must not index the now empty list.

    running = true;
    menu.mods_dirty = true;
    menu.mod_scan_queued = false;
    menu.process_event({EventType::Update});
    require(scans == 2 && fetches == 3 && menu.rebuilds == 3,
            "Internal updates during gameplay must still rebuild without rescanning");
    require(!menu.mods_dirty && !menu.mod_scan_queued, "Queued update flags must be cleared");

    recomp::mods::ModDetails selected{};
    selected.mod_id = "texture";
    selected.display_name = "Texture pack";
    selected.version = recomp::Version{7, 0, 0};
    selected.runtime_toggleable = true;
    menu.mod_details.push_back(selected);
    menu.active_mod_index = 0;
    menu.process_event({EventType::Update});
    require(menu.panel.toggle.enabled && deprecation_queries == 1,
            "selected texture pack must allow toggling during play");
    menu.mod_details[0].runtime_toggleable = false;
    menu.process_event({EventType::Update});
    require(!menu.panel.toggle.enabled, "startup-only pack must stay locked during play");
    running = false;
    menu.process_event({EventType::Update});
    require(menu.panel.toggle.enabled, "launcher must allow selecting startup-only packs");

    Entry package_entry, builtin_entry;
    menu.mod_entry_buttons = {&package_entry, &builtin_entry};
    menu.mod_selected(0);
    int controls_created = 0;
    menu.builtin_mods.push_back({{.display_name = "Built-in courses"}, [&] { ++controls_created; }});
    const int package_queries = deprecation_queries;
    menu.mod_selected(1);
    require(!package_entry.selected && builtin_entry.selected && menu.panel.displayed_name == "Built-in courses",
            "selecting a built-in row must open its details");
    menu.mod_selected(1);
    menu.process_event({EventType::Update});
    require(controls_created == 1 && deprecation_queries == package_queries,
            "built-in controls must survive repeat focus events and bypass package checks");
    menu.mod_selected(0);
    require(package_entry.selected && !builtin_entry.selected && menu.panel.displayed_name == "Texture pack",
            "switching back to a package must restore its details");
    std::cout << "Mod menu refresh checks passed\n";
}
