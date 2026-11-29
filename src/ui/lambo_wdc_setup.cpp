#include "lambo_wdc_setup.h"

#if !defined(__ANDROID__)
#include "lambo_mods.h"
#include "lambo_paths.h"
#include "lambo_track_patch.h"
#include "lambo_wdc.h"
#include "recompui/recompui.h"
#include "elements/ui_label.h"
#include "util/file.h"

#include <atomic>
#include <thread>
#endif

namespace lambo::ui {

#if !defined(__ANDROID__)
namespace {

using wdc::State;
using recompui::ButtonStyle;
constexpr char title[] = "World Driver Championship tracks";
constexpr char overview[] =
    "58 course variants for Time Trials and Single Race. These races share Circuit 1’s record slot. "
    "Use a separate profile to protect your records. Courses use generated roads without the original scenery, "
    "textures, barriers or banking.";

recompui::Label* status = nullptr;
std::filesystem::path profile;
State state = State::Missing;
std::jthread worker;
std::atomic<unsigned> progress{0};
std::atomic<bool> done{false};
std::string result;
std::string last_status;

void show_status(const std::string& text) {
    if (status && last_status != text) {
        auto context = recompui::get_launcher_context_id();
        context.open();
        status->set_text(text);
        context.close();
        last_status = text;
    }
}

void info(const std::string& text) {
    recompui::open_info_prompt(title, text, "OK", {}, ButtonStyle::Tertiary);
}

std::string conflict() {
    if (mods::standalone_wdc_enabled())
        return "Disable the standalone World Driver Championship package in Mods & texture packs to use the built-in courses.";
    if (track_patch::active_package_id())
        return "Close the game and relaunch without a Track Lab package to use the built-in courses.";
    return {};
}

void pick_rom() {
    recompui::file::open_file_dialog([](bool selected, const std::filesystem::path& rom) {
        if (!selected) return;
        progress.store(0, std::memory_order_relaxed);
        done.store(false, std::memory_order_relaxed);
        worker = std::jthread([rom, profile = profile](std::stop_token stop) {
            result = wdc::prepare(profile, rom, [stop](unsigned count) {
                progress.store(count, std::memory_order_relaxed);
                return !stop.stop_requested();
            });
            done.store(true, std::memory_order_release);
        });
    });
}

} // namespace

void initialize_wdc_setup(recompui::Label* label) {
    status = label;
    profile = paths::app_config_dir();
    state = wdc::read_profile(profile).state;
    last_status.clear();
}

void open_wdc_setup() {
    if (worker.joinable()) {
        worker.request_stop();
        return;
    }
    const bool disabling = state == State::Enabled;
    if (!disabling) {
        if (const auto problem = conflict(); !problem.empty()) {
            info(problem);
            return;
        }
    }
    const bool ready = disabling || state == State::Disabled;
    const std::string description = (state == State::Invalid
        ? "The saved courses need to be prepared again. Choose your USA World Driver Championship .z64 ROM.\n\n"
        : ready ? "" : "Choose your USA World Driver Championship .z64 ROM to prepare the courses.\n\n") +
        std::string(overview);
    recompui::open_choice_prompt(title, description, disabling ? "Disable" : ready ? "Enable" : "Choose ROM",
        "Cancel", [ready, disabling] {
            if (!ready) {
                pick_rom();
                return;
            }
            // Deliver the result on the next frame, after the choice closes.
            done.store(false, std::memory_order_relaxed);
            worker = std::jthread([disabling, profile = profile] {
                result = wdc::set_enabled(profile, !disabling);
                done.store(true, std::memory_order_release);
            });
        }, [] {}, ButtonStyle::Primary, ButtonStyle::Tertiary);
}

bool wdc_setup_busy() { return worker.joinable(); }

void tick_wdc_setup() {
    if (!status) return;
    if (worker.joinable()) {
        if (!done.load(std::memory_order_acquire)) {
            const auto count = progress.load(std::memory_order_relaxed);
            if (worker.get_stop_token().stop_requested()) show_status("Cancelling preparation…");
            else if (state == State::Enabled || state == State::Disabled) show_status("Saving selection…");
            else if (count == 0) show_status("Validating ROM… Select again to cancel");
            else show_status("Preparing " + std::to_string(count) + " of 58 courses… Select again to cancel");
            return;
        }
        worker.join();
        state = wdc::read_profile(profile).state;
        if (result.empty()) {
            info(state == State::Enabled
                ? "Courses enabled. Choose Start Engine, then browse past the stock circuits in Time Trials or Single Race."
                : "Courses disabled. Choose Start Engine to return to the stock circuit list.");
        } else {
            info(result);
        }
    }
    switch (state) {
    case State::Missing: show_status("Set up 58 extra course variants"); break;
    case State::Invalid: show_status("Setup needed again · Select to choose ROM"); break;
    case State::Disabled: show_status("Disabled · Select to enable"); break;
    case State::Enabled: show_status("Enabled · Select to manage"); break;
    }
}

void shutdown_wdc_setup() {
    status = nullptr;
    if (worker.joinable()) {
        worker.request_stop();
        worker.join();
    }
}

#else
// Android uses its native launcher and Storage Access Framework picker.
void initialize_wdc_setup(recompui::Label*) {}
void open_wdc_setup() {}
void tick_wdc_setup() {}
bool wdc_setup_busy() { return false; }
void shutdown_wdc_setup() {}
#endif

} // namespace lambo::ui
