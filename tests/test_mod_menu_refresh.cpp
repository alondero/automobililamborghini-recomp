// Exercise the production ModMenu refresh, selection and update methods without a renderer.
#include "librecomp/mods.hpp"
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <unordered_set>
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
const std::vector<char>& get_mod_thumbnail(const std::string&) {
    static const std::vector<char> empty;
    return empty;
}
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
enum class EventType { Update, Drag };
struct Event { EventType type; };
struct EventDrag {};
enum class Display { Flex, None };
struct ContextId {
    bool open_if_not_already() { return false; }
    void close() {}
    template <typename T, typename... Args>
    T* create_element(Args... args) { return new T(args...); }
};
struct Element {};
void release_image(const std::string&) { ++releases; }
std::string generate_thumbnail_src_for_mod(const std::string&) { return {}; }
void queue_image_from_bytes_file(const std::string&, const std::vector<char>&) {}
bool is_mod_enabled_or_auto(const std::string&) { return false; }
ContextId get_current_context() { return {}; }
struct Button {
    bool enabled = false;
    void set_enabled(bool value) { enabled = value; }
};
struct Container : Element {
    int cleared = 0;
    Display display = Display::Flex;
    void clear_children() { ++cleared; }
    void set_display(Display value) { display = value; }
};
struct ModEntrySpacer {
    explicit ModEntrySpacer(Element*) {}
};
struct Entry {
    bool selected = false;
    bool enabled = false;
    std::string thumbnail;
    std::string display_name;
    void set_selected(bool value) { selected = value; }
    void set_mod_enabled(bool value) { enabled = value; }
};
struct ModEntryButton : Entry {
    uint32_t index;
    std::function<void(uint32_t)> selected_callback;
    std::function<void(uint32_t, EventDrag)> drag_callback;
    ModEntryButton(Element*, uint32_t index) : index(index) {}
    void set_mod_selected_callback(std::function<void(uint32_t)> callback) {
        selected_callback = std::move(callback);
    }
    void set_mod_drag_callback(std::function<void(uint32_t, EventDrag)> callback) {
        drag_callback = std::move(callback);
    }
    void set_mod_details(const recomp::mods::ModDetails& details) {
        display_name = details.display_name;
    }
    void set_mod_thumbnail(const std::string& value) { thumbnail = value; }
};
struct Panel {
    Button toggle;
    std::string displayed_name;
    Element builtin_controls;
    Button* get_enable_toggle() { return &toggle; }
    bool toggle_enabled = false;
    bool toggle_label_visible = false;
    std::string toggle_notice;
    void set_mod_details(const recomp::mods::ModDetails& details, const std::string&, bool, bool enabled,
                         bool label_visible, bool, recomp::mods::DeprecationStatus,
                         const std::string& notice = "") {
        displayed_name = details.display_name;
        toggle_enabled = enabled;
        toggle_label_visible = label_visible;
        toggle_notice = notice;
    }
    void set_builtin_mod_details(const recomp::mods::ModDetails& details,
                                 const std::function<void(ContextId, Element*)>& create_controls) {
        displayed_name = details.display_name;
        create_controls(ContextId{}, &builtin_controls);
    }
};
struct BuiltinMod {
    recomp::mods::ModDetails details;
    std::function<bool()> is_enabled;
    std::function<void(ContextId, Element*)> create_controls;
};
using ModToggleNoticeProvider = std::function<std::string(const recomp::mods::ModDetails&)>;
namespace config {
inline ContextId get_config_context_id() { return {}; }
}
struct ModMenu {
    Button install, refresh;
    Panel panel;
    Container list_scroll, body, body_empty;
    Button *install_mods_button = &install, *refresh_button = &refresh;
    Panel* mod_details_panel = &panel;
    Container *list_scroll_container = &list_scroll;
    Container *body_container = &body;
    Container *body_empty_container = &body_empty;
    std::vector<recomp::mods::ModDetails> mod_details;
    std::vector<BuiltinMod> builtin_mods;
    ModToggleNoticeProvider toggle_notice_provider;
    std::vector<Entry*> mod_entry_buttons;
    std::vector<ModEntrySpacer*> mod_entry_spacers;
    std::vector<size_t> mod_entry_middles;
    std::unordered_set<std::string> loaded_thumbnails = {"thumbnail"};
    std::string game_mod_id = "lamborghini";
    bool mods_dirty = false, mod_scan_queued = false;
    int active_mod_index = -1;
    void refresh_mods(bool);
    void mod_selected(uint32_t);
    void process_event(const Event&);
    void create_mod_list();
    void mod_dragged(uint32_t, EventDrag) {}
};
inline ModMenu* mod_menu = nullptr;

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
    require(scans == 1 && releases == 1 && fetches == 1 && menu.list_scroll.cleared == 1,
            "Refresh during gameplay must discover packages and rebuild the list");

    running = false;
    menu.process_event({EventType::Update});
    require(menu.refresh.enabled && menu.install.enabled,
            "Launcher controls must recover after a failed game start");
    menu.active_mod_index = 0;
    menu.refresh_mods(true);
    require(scans == 2 && fetches == 2 && releases == 2 && menu.list_scroll.cleared == 2,
            "Launcher refresh must rescan packages and rebuild the list");
    require(menu.active_mod_index == -1,
            "Removing the last mod must clear its selection before rebuilding");
    menu.process_event({EventType::Update}); // Must not index the now empty list.

    running = true;
    menu.mods_dirty = true;
    menu.mod_scan_queued = false;
    menu.process_event({EventType::Update});
    require(scans == 2 && fetches == 3 && menu.list_scroll.cleared == 3,
            "Internal updates during gameplay must still rebuild without rescanning");
    require(!menu.mods_dirty && !menu.mod_scan_queued, "Queued update flags must be cleared");

    recomp::mods::ModDetails selected{};
    selected.mod_id = "texture";
    selected.display_name = "Texture pack";
    selected.version = recomp::Version{7, 0, 0};
    selected.runtime_toggleable = true;
    menu.mod_details.push_back(selected);
    menu.active_mod_index = 0;
    menu.toggle_notice_provider = [](const recomp::mods::ModDetails& details) {
        return details.mod_id == "texture" ? std::string("Device-specific warning.") : std::string{};
    };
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
    recompui::Element* controls_parent = nullptr;
    menu.builtin_mods.push_back({
        {.display_name = "Built-in courses"},
        [] { return true; },
        [&](recompui::ContextId, recompui::Element* parent) {
            ++controls_created;
            controls_parent = parent;
        }});
    const int package_queries = deprecation_queries;
    menu.mod_selected(1);
    require(!package_entry.selected && builtin_entry.selected && menu.panel.displayed_name == "Built-in courses",
            "selecting a built-in row must open its details");
    require(controls_created == 1 && controls_parent == &menu.panel.builtin_controls,
            "built-in controls must be created under the details panel");
    menu.mod_selected(1);
    menu.process_event({EventType::Update});
    require(controls_created == 1 && deprecation_queries == package_queries,
            "built-in controls must survive repeat focus events and bypass package checks");
    running = true;
    menu.mod_details[0].runtime_toggleable = false;
    menu.mod_selected(0);
    require(package_entry.selected && !builtin_entry.selected && menu.panel.displayed_name == "Texture pack",
            "switching back to a package must restore its details");
    require(!menu.panel.toggle_enabled &&
               menu.panel.toggle_notice == "Restart required before changing this mod.\nDevice-specific warning.",
            "startup-only package selection must explain the restart beside its enable control");
    running = false;

    bool builtin_enabled = true;
    menu.builtin_mods.back().is_enabled = [&] { return builtin_enabled; };
    menu.create_mod_list();
    require(menu.mod_entry_buttons.size() == 2,
            "create_mod_list adds installed packages then built-in rows");
    require(menu.mod_entry_spacers.size() == 3,
            "create_mod_list adds one spacer per package and two trailing spacers");
    require(menu.mod_entry_middles.size() == 1,
            "create_mod_list keeps drag middles for package rows only");
    require(menu.mod_entry_buttons[1]->display_name == "Built-in courses" &&
               menu.mod_entry_buttons[1]->thumbnail.empty() &&
               menu.mod_entry_buttons[1]->enabled,
            "built-in row shows its details, no thumbnail and its enabled state");
    builtin_enabled = false;
    mod_menu = &menu;
    refresh_builtin_mod_states();
    mod_menu = nullptr;
    require(!menu.mod_entry_buttons[1]->enabled,
            "refresh_builtin_mod_states updates built-in row enablement");
    std::cout << "Mod menu refresh checks passed\n";
}
