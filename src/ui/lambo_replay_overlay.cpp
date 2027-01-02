#include "lambo_replay_overlay.h"

#include <optional>

#include "lambo_canvas.h"
#include "lambo_prompts.h"
#include "lambo_replay_view.h"

#include "recompui/recompui.h"
#include "core/ui_context.h"
#include "ultramodern/ultramodern.hpp"
#include "util/file.h"

namespace lambo::ui {
namespace {

using recompinput::GameInput;

ReplayPrompts prompts() {
    constexpr int player = 0;
    return {
        .play = prompt_for_input(player, GameInput::A),
        .back = prompt_for_input(player, GameInput::B),
        .camera = prompt_for_input(player, GameInput::R),
        .car = prompt_for_input(player, GameInput::L),
        .photo = prompt_for_input(player, GameInput::Z),
        .skip = prompt_for_viewer_keys(0x0300),
        .speed = prompt_for_viewer_keys(0x0C00),
        .look = prompt_for_group(player, {GameInput::X_AXIS_NEG, GameInput::X_AXIS_POS, GameInput::Y_AXIS_POS, GameInput::Y_AXIS_NEG}),
        .move = prompt_for_group(player, {GameInput::C_UP, GameInput::C_DOWN, GameInput::C_LEFT, GameInput::C_RIGHT}),
        .distance = prompt_for_group(player, {GameInput::L, GameInput::R}),
        .settings = prompt_for_viewer_keys(0x0F00),
    };
}

recompui::ContextId context = recompui::ContextId::null();
std::optional<ReplayView> view;

float picture_aspect() {
    using Ratio = ultramodern::renderer::AspectRatio;
    return ultramodern::renderer::get_graphics_config().ar_option == Ratio::Original ? 4.0f / 3.0f : 0.0f;
}

} // namespace

void tick_replay() {
    viewer::Status status;
    // A menu of the port uses the whole window.
    if (ultramodern::is_game_started() && !recompui::is_context_capturing_input()) status = viewer::status();
    const bool shown = context != recompui::ContextId::null() && recompui::is_context_shown(context);
    if (status.mode == viewer::Mode::Off && !status.offered) {
        if (shown) recompui::hide_context(context);
        return;
    }
    if (context == recompui::ContextId::null()) {
        Canvas::register_element();
        context = recompui::create_context(recompui::file::get_asset_path("replay.rml"));
        context.set_captures_input(false);
        context.set_captures_mouse(false);
        context.open();
        view.emplace(context.get_document());
        context.close();
    }
    context.open();
    view->update(status, prompts(), picture_aspect(), context.get_document()->GetContext()->GetDimensions());
    context.close();
    if (!shown) recompui::show_context(context, "");
}

// The frontend destroys every context.
void shutdown_replay() {
    view.reset();
    context = recompui::ContextId::null();
}

} // namespace lambo::ui
