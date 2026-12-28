// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_texture_pack_ui.h"

#if !defined(__ANDROID__) && !defined(__PROSPERO__)
#include "lambo_file.h"
#include "lambo_http.h"
#include "lambo_log.h"
#include "lambo_paths.h"
#include "lambo_texture_pack.h"
#include "composites/ui_mod_menu.h"
#include "elements/ui_label.h"
#include "recompui/config.h"
#include "recompui/recompui.h"

#include <atomic>
#include <filesystem>
#include <string>
#include <thread>
#endif

namespace lambo::ui {

#if !defined(__ANDROID__) && !defined(__PROSPERO__)
namespace {

using namespace recompui;
using texture_pack::Outcome;
constexpr char title[] = "HD texture pack";
constexpr char overview[] =
    "Sharper artwork for cars, tracks, menus and the HUD. Download gets the newest pack from this "
    "project’s GitHub releases (about 100 MB) and puts it in your mods folder. It then appears in "
    "this list, where you can turn it on or off.";

constexpr char update_waiting[] = "The update is downloaded. It will be installed when you restart the game.";

// The frontend thread owns the job. The worker publishes its result before setting done.
std::jthread worker;
std::atomic<bool> done{false};
std::atomic<std::uint64_t> received{0};
std::atomic<std::uint64_t> total{0};
texture_pack::Result result;

std::filesystem::path staging_path() {
    // The mod scanner ignores this extension.
    return recomp::mods::get_mods_directory() / (std::string(texture_pack::file_name) + ".part");
}

// The player may have installed the pack under another file name.
std::filesystem::path known_pack() { return recomp::mods::get_mod_filename(texture_pack::mod_id); }

std::filesystem::path target_path() {
    const auto known = known_pack();
    return known.empty() ? recomp::mods::get_mods_directory() / texture_pack::file_name : known;
}

void start_download() {
    if (worker.joinable()) {
        worker.request_stop();
        return;
    }
    if (!http::available()) {
        open_info_prompt(title, "Downloads need the libcurl library, which is not installed. Install it, or get " +
            std::string(texture_pack::file_name) + " from " + texture_pack::releases_page +
            " and choose Install .nrm/.rtz Mods.", "OK", {}, ButtonStyle::Tertiary);
        return;
    }
    std::error_code ec;
    if (ultramodern::is_game_started() && std::filesystem::exists(texture_pack::pending_path(target_path()), ec)) {
        open_info_prompt(title, update_waiting, "OK", {}, ButtonStyle::Tertiary);
        return;
    }
    done.store(false, std::memory_order_relaxed);
    received.store(0, std::memory_order_relaxed);
    total.store(0, std::memory_order_relaxed);
    worker = std::jthread([installed = target_path(), staging = staging_path()](std::stop_token stop) {
        result = texture_pack::fetch(installed, staging, "LamborghiniRecomp/" LAMBO_VERSION, http::perform, stop,
            [](std::uint64_t count, std::uint64_t size) {
                total.store(size, std::memory_order_relaxed);
                received.store(count, std::memory_order_relaxed);
            });
        done.store(true, std::memory_order_release);
    });
}

std::string install() {
    const bool playing = ultramodern::is_game_started();
    const auto known = known_pack();
    const auto target = target_path();
    // The runtime and the renderer keep an installed pack open during play.
    const bool wait = playing && !known.empty();

    if (!playing) recomp::mods::close_mods();
    std::string error;
    const bool replaced = file::atomic_replace(staging_path(),
        wait ? texture_pack::pending_path(target) : target, error);
    if (replaced && wait) return update_waiting;
    // An older update that could not be installed at startup must not replace this one.
    std::error_code ec;
    if (replaced) std::filesystem::remove(texture_pack::pending_path(target), ec);
    recomp::mods::scan_mods();
    update_mod_list(false);
    if (!replaced) {
        LAMBO_LOG_ERROR("mods", "texture pack: %s\n", error.c_str());
        return "The pack was downloaded but could not be put in the mods folder. Check that " +
            paths::path_to_utf8(target) + " can be replaced, then try again.";
    }
    LAMBO_LOG_INFO("mods", "texture pack installed\n");
    if (known_pack().empty())
        return "The pack was downloaded, but this version of the game cannot use it. Update the game, then try again.";
    return recomp::mods::is_mod_enabled(texture_pack::mod_id)
        ? "The HD texture pack is installed and turned on."
        : "The HD texture pack is installed. Select it in the Mods list and turn it on.";
}

class DownloadControls;
DownloadControls* controls = nullptr;

class DownloadControls : public Container {
public:
    DownloadControls(ResourceId id, Element* parent)
        : Container(id, parent, FlexDirection::Row, JustifyContent::SpaceBetween) {
        auto context = get_current_context();
        set_width(100.0f, Unit::Percent);
        set_align_items(AlignItems::Center);
        set_gap(16.0f);

        status = context.create_element<Label>(this, LabelStyle::Small);
        status->set_min_width(0.0f);
        action = context.create_element<Button>(this, "Download", ButtonStyle::Secondary);
        action->set_flex_shrink(0.0f);
        action->add_pressed_callback(start_download);
        // Installing rebuilds the mod list and with it these controls.
        installed = !known_pack().empty();
        controls = this;
        refresh();
    }

    ~DownloadControls() override { if (controls == this) controls = nullptr; }

    void refresh() {
        const bool busy = worker.joinable();
        const bool cancelling = busy && worker.get_stop_token().stop_requested();
        std::string message;
        if (cancelling) message = "Cancelling…";
        else if (busy) {
            const auto size = total.load(std::memory_order_relaxed);
            message = size == 0 ? "Checking for the newest pack…"
                : "Downloading " + std::to_string(received.load(std::memory_order_relaxed) / 1'000'000) +
                    " of " + std::to_string(size / 1'000'000) + " MB…";
        } else message = installed ? "Installed" : "Not installed";
        if (message == last_status) return;
        auto context = config::get_config_context_id();
        const bool opened = context.open_if_not_already();
        status->set_text(message);
        action->set_text(busy ? "Cancel" : installed ? "Update" : "Download");
        action->set_enabled(!cancelling);
        if (opened) context.close();
        last_status = std::move(message);
    }

private:
    Label* status = nullptr;
    Button* action = nullptr;
    bool installed = false;
    std::string last_status;
};

} // namespace

recompui::BuiltinMod create_texture_pack_entry() {
    return {
        .details = {
            .display_name = title,
            .description = overview,
            .short_description = "Download or update the HD textures",
        },
        // This row is a tool, not a mod. The installed pack has its own row and switch.
        .is_enabled = [] { return true; },
        .create_controls = [](recompui::ContextId context, recompui::Element* parent) {
            context.create_element<DownloadControls>(parent);
        },
    };
}

void tick_texture_pack() {
    if (!worker.joinable()) return;
    if (done.load(std::memory_order_acquire)) {
        worker.join();
        worker = {};
        std::string message;
        switch (result.outcome) {
        case Outcome::Failed: message = result.error; break;
        case Outcome::Cancelled: break;
        case Outcome::UpToDate:
            // The file can be newer than the last scan of the mods folder.
            if (known_pack().empty()) {
                recomp::mods::scan_mods();
                update_mod_list(false);
            }
            message = "You already have the newest pack. Select it in the Mods list to turn it on or off.";
            break;
        case Outcome::Downloaded: message = install(); break;
        }
        if (!message.empty()) {
            if (is_context_shown(config::get_config_context_id()) && !is_prompt_open())
                open_info_prompt(title, message, "OK", {}, ButtonStyle::Tertiary);
            else open_notification(title, message);
        }
    }
    if (controls) controls->refresh();
}

void shutdown_texture_pack() {
    if (!worker.joinable()) return;
    worker.request_stop();
    worker.join();
}

#else
void tick_texture_pack() {}
void shutdown_texture_pack() {}
#endif

} // namespace lambo::ui
