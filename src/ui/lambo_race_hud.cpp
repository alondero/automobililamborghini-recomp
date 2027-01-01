#include "lambo_race_hud.h"

#include <chrono>
#include <optional>

#include "lambo_canvas.h"
#include "lambo_config.h"
#include "lambo_hud_style.h"
#include "lambo_mirror.h"
#include "lambo_prompts.h"
#include "lambo_race_hud_view.h"
#include "lambo_race_snapshot.h"

#include "recompui/recompui.h"
#include "core/ui_context.h"
#include "ultramodern/ultramodern.hpp"
#include "util/file.h"

namespace lambo::ui {
namespace {

using Clock = std::chrono::steady_clock;

class RaceHud {
public:
    void tick() {
        const Clock::time_point now = Clock::now();
        const double seconds = last ? std::chrono::duration<double>(now - *last).count() : 0;
        last = now;
        hud::native_ready.store(true, std::memory_order_release);
        const hud_style style = hud::style();
        race::Snapshot snapshot;
        // A menu of the port uses the whole window.
        if (style != HUD_STYLE_ORIGINAL && ultramodern::is_game_started() && !recompui::is_context_capturing_input())
            snapshot = race::latest();
        const bool shown = context != recompui::ContextId::null() && recompui::is_context_shown(context);
        if (!snapshot.valid) {
            if (shown) recompui::hide_context(context);
            return;
        }
        if (context == recompui::ContextId::null()) create();
        context.open();
        auto* document = context.get_document();
        RaceHudOptions options;
        options.style = style;
        options.picture_aspect = picture_aspect();
        options.mirror_bottom = mirror::shown_bottom();
        options.tires = lambo::config::tire_display();
        for (int player = 0; player < race::kPlayers; ++player)
            options.pit[std::size_t(player)] = pit_prompts(player);
        view->update(snapshot, options, document->GetContext()->GetDimensions(), seconds);
        context.close();
        if (!shown) recompui::show_context(context, "");
    }

private:
    static float picture_aspect() {
        using Ratio = ultramodern::renderer::AspectRatio;
        return ultramodern::renderer::get_graphics_config().ar_option == Ratio::Original ? 4.0f / 3.0f : 0.0f;
    }

    void create() {
        Canvas::register_element();
        context = recompui::create_context(recompui::file::get_asset_path("race_hud.rml"));
        context.set_captures_input(false);
        context.set_captures_mouse(false);
        context.open();
        view.emplace(context.get_document());
        context.close();
    }

    recompui::ContextId context = recompui::ContextId::null();
    std::optional<RaceHudView> view;
    std::optional<Clock::time_point> last;
};

std::optional<RaceHud> instance;

} // namespace

void tick_race_hud() {
    if (!instance) instance.emplace();
    instance->tick();
}

// The frontend destroys every context.
void shutdown_race_hud() {
    hud::native_ready.store(false, std::memory_order_release);
    instance.reset();
}

} // namespace lambo::ui
