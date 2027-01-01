#include "lambo_showroom_overlay.h"

#include <chrono>
#include <optional>

#include "lambo_canvas.h"
#include "lambo_prompts.h"
#include "lambo_showroom_view.h"

#include "recompui/recompui.h"
#include "core/ui_context.h"
#include "ultramodern/ultramodern.hpp"
#include "util/file.h"

namespace lambo::ui {
namespace {

using Clock = std::chrono::steady_clock;

class ShowroomOverlay {
public:
    void tick() {
        const Clock::time_point now = Clock::now();
        const double seconds = last ? std::chrono::duration<double>(now - *last).count() : 0;
        last = now;
        showroom::Snapshot snapshot;
        // A menu of the port uses the whole window.
        if (ultramodern::is_game_started() && !recompui::is_context_capturing_input()) snapshot = showroom::latest();
        const bool shown = context != recompui::ContextId::null() && recompui::is_context_shown(context);
        if (!snapshot.valid) {
            if (shown) recompui::hide_context(context);
            return;
        }
        if (context == recompui::ContextId::null()) create();
        context.open();
        auto* document = context.get_document();
        view->update(snapshot, showroom_prompts(snapshot.player), picture_aspect(),
                     document->GetContext()->GetDimensions(), seconds);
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
        context = recompui::create_context(recompui::file::get_asset_path("showroom.rml"));
        context.set_captures_input(false);
        context.set_captures_mouse(false);
        context.open();
        view.emplace(context.get_document());
        context.close();
    }

    recompui::ContextId context = recompui::ContextId::null();
    std::optional<ShowroomView> view;
    std::optional<Clock::time_point> last;
};

std::optional<ShowroomOverlay> instance;

} // namespace

void tick_showroom() {
    if (!instance) instance.emplace();
    instance->tick();
}

// The frontend destroys every context.
void shutdown_showroom() {
    instance.reset();
}

} // namespace lambo::ui
