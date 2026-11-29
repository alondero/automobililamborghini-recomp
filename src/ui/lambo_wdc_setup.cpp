#include "lambo_wdc_setup.h"

#include "recompui/config.h"

#if !defined(__ANDROID__)
#include "lambo_mods.h"
#include "lambo_paths.h"
#include "lambo_track_patch.h"
#include "lambo_wdc.h"
#include "composites/ui_mod_menu.h"
#include "elements/ui_label.h"
#include "recompui/recompui.h"
#include "util/file.h"

#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#endif

namespace lambo::ui {

#if !defined(__ANDROID__)
namespace {

using namespace recompui;
using wdc::State;
constexpr char title[] = "World Driver Championship tracks";
constexpr char overview[] =
    "58 course variants for Time Trials and Single Race. These races share Circuit 1’s record slot. "
    "Use a separate profile to protect your records. Choose your WDC cartridge to import the "
    "original track scenery and textures.";

// The controls exist only while the WDC row is selected. The frontend thread
// owns the job, and the worker publishes its result before setting done.
State state = State::Missing;
bool restart_required = false;
std::future<std::filesystem::path> picker;
std::jthread worker;
std::atomic<unsigned> progress{0};
std::atomic<bool> done{false};
std::string result;

bool needs_rom() { return state == State::Missing || state == State::Invalid; }

void info(const std::string& message) {
    open_info_prompt(title, message, "OK", {}, ButtonStyle::Tertiary);
}

std::string conflict() {
    if (mods::standalone_wdc_enabled())
        return "Turn off the standalone World Driver Championship package in Settings > Mods before starting the game.";
    if (track_patch::active_package_id())
        return "Restart without a Track Lab package to use the built-in courses.";
    return {};
}

void open_wdc_setup() {
    if (worker.joinable() && needs_rom()) {
        worker.request_stop();
        return;
    }
    if (wdc_setup_busy()) return;

    const bool disabling = state == State::Enabled;
    if (!disabling) {
        if (const auto problem = conflict(); !problem.empty()) {
            info(problem);
            return;
        }
    }
    const bool choose_rom = needs_rom();
    const std::string description = choose_rom
        ? "Choose your unmodified North American World Driver Championship ROM in .z64 format.\n\n" +
            std::string(overview)
        : overview;
    open_choice_prompt(title, description, choose_rom ? "Choose ROM" : disabling ? "Disable" : "Enable",
        "Cancel", [choose_rom, disabling] {
            if (choose_rom) {
                auto selection = std::make_shared<std::promise<std::filesystem::path>>();
                picker = selection->get_future();
                file::open_file_dialog([selection](bool selected, const std::filesystem::path& rom) {
                    selection->set_value(selected ? rom : std::filesystem::path{});
                });
                return;
            }
            done.store(false, std::memory_order_relaxed);
            worker = std::jthread([disabling, profile = paths::app_config_dir()] {
                result = wdc::set_enabled(profile, !disabling);
                done.store(true, std::memory_order_release);
            });
        }, [] {}, ButtonStyle::Primary, ButtonStyle::Tertiary);
}

class SetupControls;
SetupControls* setup_controls = nullptr;

class SetupControls : public Container {
public:
    SetupControls(ResourceId id, Element* parent)
        : Container(id, parent, FlexDirection::Row, JustifyContent::SpaceBetween) {
        auto context = get_current_context();
        set_width(100.0f, Unit::Percent);
        set_align_items(AlignItems::Center);
        set_gap(16.0f);

        status = context.create_element<Label>(this, LabelStyle::Small);
        status->set_min_width(0.0f);
        manage = context.create_element<Button>(this, "Manage", ButtonStyle::Secondary);
        manage->set_flex_shrink(0.0f);
        manage->add_pressed_callback(open_wdc_setup);
        setup_controls = this;
        refresh();
    }

    ~SetupControls() override { setup_controls = nullptr; }

    void refresh() {
        std::string message;
        const bool preparing = worker.joinable() && needs_rom();
        const bool cancelling = preparing && worker.get_stop_token().stop_requested();
        if (picker.valid()) message = "Waiting for ROM selection…";
        else if (cancelling) message = "Cancelling preparation…";
        else if (preparing) {
            const auto count = progress.load(std::memory_order_relaxed);
            message = count == 0 ? "Validating ROM…"
                : "Preparing " + std::to_string(count) + " of " + std::to_string(wdc::course_count) + " courses…";
        } else if (worker.joinable()) message = "Saving selection…";
        else {
            switch (state) {
            case State::Missing: message = "Set up 58 extra course variants"; break;
            case State::Invalid: message = "Choose your ROM to prepare the courses again"; break;
            case State::Disabled: message = "Disabled"; break;
            case State::Enabled: message = "Enabled"; break;
            }
            if (restart_required) message += " · Restart the game to apply";
        }
        if (message == last_status) return;
        auto context = config::get_config_context_id();
        const bool opened = context.open_if_not_already();
        status->set_text(message);
        manage->set_text(preparing ? "Cancel" : "Manage");
        manage->set_enabled(!wdc_setup_busy() || (preparing && !cancelling));
        if (opened) context.close();
        last_status = std::move(message);
    }

private:
    Label* status = nullptr;
    Button* manage = nullptr;
    std::string last_status;
};

} // namespace

recompui::BuiltinMod create_wdc_mod_entry() {
    if (!wdc_setup_busy()) state = wdc::read_profile(paths::app_config_dir()).state;
    return {
        .details = {
            .display_name = title,
            .description = overview,
            .short_description = "Import 58 course variants from your WDC ROM",
        },
        .is_enabled = [] { return state == State::Enabled; },
        .create_controls = [](recompui::ContextId context, recompui::Element* parent) {
            context.create_element<SetupControls>(parent);
        },
    };
}

bool wdc_setup_busy() { return picker.valid() || worker.joinable(); }

void tick_wdc_setup() {
    if (!wdc_setup_busy()) return;
    if (picker.valid() && picker.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto rom = picker.get();
        if (!rom.empty()) {
            progress.store(0, std::memory_order_relaxed);
            done.store(false, std::memory_order_relaxed);
            worker = std::jthread([rom = std::move(rom), profile = paths::app_config_dir()](std::stop_token stop) {
                result = wdc::prepare(profile, rom, [stop](unsigned count) {
                    progress.store(count, std::memory_order_relaxed);
                    return !stop.stop_requested();
                });
                done.store(true, std::memory_order_release);
            });
        }
    }
    if (worker.joinable() && done.load(std::memory_order_acquire)) {
        worker.join();
        state = wdc::read_profile(paths::app_config_dir()).state;
        if (result.empty()) {
            restart_required = ultramodern::is_game_started();
            result = state == State::Enabled ? "Courses enabled." : "Courses disabled.";
            if (restart_required) result += " Close and reopen the game to apply the change.";
        }
        recompui::refresh_builtin_mod_states();
        if (is_context_shown(config::get_config_context_id()) && !is_prompt_open()) info(result);
        else open_notification(title, result);
    }
    if (setup_controls) setup_controls->refresh();
}

void shutdown_wdc_setup() {
    picker = {};
    if (worker.joinable()) {
        worker.request_stop();
        worker.join();
    }
}

#else
void tick_wdc_setup() {}
bool wdc_setup_busy() { return false; }
void shutdown_wdc_setup() {}
#endif

} // namespace lambo::ui
