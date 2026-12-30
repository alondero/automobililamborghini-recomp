// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_name_keyboard.h"

#include "elements/ui_button.h"
#include "elements/ui_container.h"
#include "elements/ui_label.h"
#include "recompui/recompui.h"

#include <utility>

namespace lambo::ui {
namespace {

using namespace recompui;

constexpr size_t max_length = 12;  // The game's name buffer.
constexpr int letters_per_row = 9;
constexpr float key_width = 64.0f;
constexpr float space_width = 104.0f;
// The last row is the widest: eight letters, Space and their gaps, 680 in all.
constexpr float panel_width = 732.0f;

struct Keyboard {
    ContextId context = ContextId::null();
    ContextId owner = ContextId::null();  // The menu the keyboard was opened from.
    Label* preview = nullptr;
    Button* first_key = nullptr;
    std::string text;
    std::function<void(const std::string&)> commit;
} keyboard;

void show_text() {
    keyboard.preview->set_text(keyboard.text.empty() ? "_"
        : keyboard.text.size() < max_length ? keyboard.text + "_" : keyboard.text);
}

void type(char letter) {
    if (keyboard.text.size() >= max_length) return;
    keyboard.text.push_back(letter);
    show_text();
}

void erase() {
    if (keyboard.text.empty()) return;
    keyboard.text.pop_back();
    show_text();
}

// Runs from a button of the keyboard, so its context is the open one.
void close(bool accept) {
    auto commit = std::move(keyboard.commit);
    keyboard.commit = {};
    hide_context(keyboard.context);
    if (!accept || !commit) return;
    ContextId previous = try_close_current_context();
    if (keyboard.owner != ContextId::null()) keyboard.owner.open();
    commit(keyboard.text);
    if (keyboard.owner != ContextId::null()) keyboard.owner.close();
    if (previous != ContextId::null()) previous.open();
}

// The Back button rubs out a letter, and leaves once there is nothing to rub out.
class KeyboardWindow : public Element {
public:
    KeyboardWindow(ResourceId id, Element* parent)
        : Element(id, parent, Events(EventType::MenuAction), "div", false) {}

protected:
    void process_event(const Event& event) override {
        if (event.type != EventType::MenuAction) return;
        if (std::get<EventMenuAction>(event.variant).action != MenuAction::Back) return;
        if (keyboard.text.empty()) close(false);
        else erase();
    }
    std::string_view get_type_name() override { return "KeyboardWindow"; }
};

Button* add_key(ContextId context, Element* row, const std::string& label, float width) {
    auto* key = context.create_element<Button>(row, label, ButtonStyle::Secondary, ButtonSize::Medium);
    key->set_width(width);
    return key;
}

Container* add_row(ContextId context, Element* parent) {
    auto* row = context.create_element<Container>(parent, FlexDirection::Row, JustifyContent::Center);
    row->set_as_navigation_container(NavigationType::Horizontal);
    row->set_width(100.0f, Unit::Percent);
    row->set_gap(8.0f);
    return row;
}

void build() {
    ContextId context = create_context();
    context.open();
    keyboard.context = context;

    auto* window = context.create_element<KeyboardWindow>(context.get_root_element());
    window->set_display(Display::Flex);
    window->set_position(Position::Absolute);
    window->set_top(0);
    window->set_right(0);
    window->set_bottom(0);
    window->set_left(0);
    window->set_align_items(AlignItems::Center);
    window->set_justify_content(JustifyContent::Center);
    window->set_background_color(theme::color::BGOverlay);

    auto* panel = context.create_element<Container>(window, FlexDirection::Column, JustifyContent::FlexStart);
    panel->set_as_navigation_container(NavigationType::Vertical);
    panel->set_width(panel_width);
    panel->set_padding(24.0f);
    panel->set_gap(8.0f);
    panel->set_align_items(AlignItems::Center);
    panel->set_border_width(theme::border::width);
    panel->set_border_radius(theme::border::radius_lg);
    panel->set_border_color(theme::color::WhiteA20);
    panel->set_background_color(theme::color::ModalOverlay);

    context.create_element<Label>(panel, "Player Name", LabelStyle::Normal);
    keyboard.preview = context.create_element<Label>(panel, "_", LabelStyle::Large);
    keyboard.preview->set_margin_bottom(12.0f);

    Container* row = nullptr;
    for (char letter = 'A'; letter <= 'Z'; ++letter) {
        if ((letter - 'A') % letters_per_row == 0) row = add_row(context, panel);
        auto* key = add_key(context, row, std::string(1, letter), key_width);
        key->add_pressed_callback([letter] { type(letter); });
        if (letter == 'A') keyboard.first_key = key;
    }
    add_key(context, row, "Space", space_width)->add_pressed_callback([] { type(' '); });

    row = add_row(context, panel);
    add_key(context, row, "Delete", 160.0f)->add_pressed_callback(erase);
    add_key(context, row, "Cancel", 160.0f)->add_pressed_callback([] { close(false); });
    add_key(context, row, "Done", 160.0f)->add_pressed_callback([] { close(true); });

    context.close();
}

} // namespace

void open_name_keyboard(const std::string& current, std::function<void(const std::string&)> commit) {
    ContextId previous = try_close_current_context();
    if (keyboard.context == ContextId::null()) build();
    keyboard.owner = previous;
    keyboard.text = current.substr(0, max_length);
    keyboard.commit = std::move(commit);
    show_context(keyboard.context, "");
    keyboard.context.open();
    show_text();
    keyboard.first_key->focus();
    keyboard.context.close();
    if (previous != ContextId::null()) previous.open();
}

} // namespace lambo::ui
