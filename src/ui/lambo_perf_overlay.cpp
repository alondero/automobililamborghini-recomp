#include "lambo_perf_overlay.h"

#include "lambo_config.h"
#include "lambo_performance.h"

#include "elements/ui_container.h"
#include "elements/ui_label.h"
#include "recompui/recompui.h"
#include "ultramodern/ultramodern.hpp"

#include <chrono>

namespace lambo::ui {
namespace {

using namespace recompui;
using Clock = std::chrono::steady_clock;
constexpr auto kRefresh = std::chrono::milliseconds(500);

class PerfOverlay {
public:
    void tick() {
        const int mode = config_mode();
        // The menus use the whole window, and the launcher needs to be the only page.
        const bool wanted = mode != performance::Off && ultramodern::is_game_started() && !is_context_capturing_input();
        const bool shown = context != ContextId::null() && is_context_shown(context);
        if (!wanted) {
            if (shown) hide_context(context);
            return;
        }
        const auto now = Clock::now();
        if (shown && mode == shown_mode && now < next) return;
        next = now + kRefresh;
        if (context == ContextId::null()) create();
        const auto text = performance::describe(performance::latest(), mode);
        context.open();
        const auto size = performance::card(mode);
        card->set_width(float(size.width));
        card->set_height(float(size.height));
        card->set_margin_left(float(-size.width / 2));
        for (size_t i = 0; i < lines.size(); ++i) {
            lines[i]->set_text(text[i]);
            lines[i]->set_display(text[i].empty() ? Display::None : Display::Block);
        }
        context.close();
        shown_mode = mode;
        if (!shown) show_context(context, "");
    }

private:
    static int config_mode() { return lambo::config::choice(lambo::config::Choice::PerformanceOverlay); }

    void create() {
        context = create_context();
        context.set_captures_input(false);
        context.set_captures_mouse(false);
        context.open();
        auto* root = context.get_root_element();
        root->set_pointer_events(PointerEvents::None);
        card = context.create_element<Container>(root, FlexDirection::Column, JustifyContent::Center);
        card->set_position(Position::Absolute);
        card->set_bottom(float(performance::kBottomGap));
        card->set_left(50.0f, Unit::Percent);
        card->set_align_items(AlignItems::Center);
        card->set_background_color({0, 0, 0, 150});
        card->set_border_radius(8.0f);
        for (auto& line : lines) line = context.create_element<Label>(card, "", theme::Typography::LabelSM);
        context.close();
    }

    ContextId context = ContextId::null();
    Container* card = nullptr;
    std::array<Label*, 3> lines{};
    int shown_mode = performance::Off;
    Clock::time_point next{};
};

PerfOverlay& overlay() {
    static PerfOverlay instance;
    return instance;
}

} // namespace

void tick_perf_overlay() { overlay().tick(); }
void shutdown_perf_overlay() { overlay() = {}; } // the frontend destroys every context

} // namespace lambo::ui
