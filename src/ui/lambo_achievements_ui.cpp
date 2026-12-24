// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_achievements_ui.h"

#if !defined(__ANDROID__)
#include "lambo_achievement_chime.h"
#include "lambo_achievements.h"

#include "elements/ui_button.h"
#include "elements/ui_container.h"
#include "elements/ui_image.h"
#include "elements/ui_label.h"
#include "elements/ui_scroll_container.h"
#include "elements/ui_text_input.h"
#include "recompui/config.h"
#include "recompui/recompui.h"
#include "ultramodern/ultramodern.hpp"

#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <vector>
#endif

namespace lambo::ui {

#if !defined(__ANDROID__)
namespace {

using namespace recompui;
using achievements::Status;
using Clock = std::chrono::steady_clock;

constexpr float row_badge_size = 64.0f;
constexpr float toast_badge_size = 80.0f;
constexpr auto toast_time = std::chrono::seconds(6);
constexpr auto badge_wait = std::chrono::seconds(3);

// ---- Badges ----

enum class BadgeState { Waiting, Ready, Failed };
std::set<std::string> queued;  // Badges this frontend's renderer already has.

// Fills `src` once the picture can be drawn. The renderer accepts each name only once.
BadgeState badge_source(const std::string& url, std::string& src) {
    if (url.empty()) return BadgeState::Failed;
    src = "?/retroachievements/" + url;
    if (queued.contains(url)) return BadgeState::Ready;
    const auto bytes = achievements::badge(url);
    if (!bytes) return BadgeState::Waiting;
    if (bytes->empty()) return BadgeState::Failed;
    queue_image_from_bytes_file(src, *bytes);
    queued.insert(url);
    return BadgeState::Ready;
}

// A square that shows a badge when it arrives.
struct Badge {
    Element* frame = nullptr;
    Image* image = nullptr;
    std::string url;
    bool settled = true;
    float size = 0;

    void create(ContextId context, Element* parent, float side) {
        size = side;
        frame = context.create_element<Element>(parent);
        frame->set_width(side);
        frame->set_height(side);
        frame->set_flex_shrink(0.0f);
        frame->set_background_color(theme::color::BGOverlay);
        frame->set_border_radius(8.0f);
    }

    void show(const std::string& next) {
        if (next == url) return;
        url = next;
        settled = false;
    }

    // Needs an open context.
    void update(ContextId context) {
        if (settled) return;
        std::string src;
        const BadgeState state = badge_source(url, src);
        if (state == BadgeState::Waiting) return;
        settled = true;
        if (state == BadgeState::Failed) return;
        if (image) { image->set_src(src); return; }
        image = context.create_element<Image>(frame, src);
        image->set_width(size);
        image->set_height(size);
    }
};

// ---- Settings tab ----

class AchievementRow : public Element {
public:
    AchievementRow(ResourceId id, Element* parent, const achievements::Achievement& achievement)
        : Element(id, parent, Events(EventType::Focus), "div") {
        auto context = get_current_context();
        set_display(Display::Flex);
        set_flex_direction(FlexDirection::Row);
        set_align_items(AlignItems::Center);
        set_gap(16.0f);
        set_padding(12.0f);
        set_margin_bottom(8.0f);
        set_border_width(theme::border::width);
        set_border_color(theme::color::BorderSoft);
        set_border_radius(theme::border::radius_md);
        // A controller scrolls the list by moving through its rows.
        set_focusable(true);
        set_tab_index_auto();
        set_nav_auto(NavDirection::Up);
        set_nav_auto(NavDirection::Down);
        focus_style.set_border_color(theme::color::Primary);
        add_style(&focus_style, focus_state);

        badge.create(context, this, row_badge_size);
        auto* words = context.create_element<Container>(this, FlexDirection::Column, JustifyContent::Center);
        words->set_flex(1.0f, 1.0f, 0.0f);
        words->set_min_width(0.0f);
        words->set_gap(4.0f);
        title = context.create_element<Label>(words, achievement.title, theme::Typography::LabelMD);
        description = context.create_element<Label>(words, achievement.description, theme::Typography::Body);
        description->set_color(theme::color::TextDim);
        auto* side = context.create_element<Container>(this, FlexDirection::Column, JustifyContent::Center);
        side->set_flex_shrink(0.0f);
        side->set_width(150.0f);
        side->set_align_items(AlignItems::FlexEnd);
        side->set_gap(4.0f);
        points = context.create_element<Label>(side, std::to_string(achievement.points) +
            (achievement.points == 1 ? " point" : " points"), theme::Typography::LabelSM);
        standing = context.create_element<Label>(side, theme::Typography::LabelSM);
        show(achievement);
    }

    uint32_t id() const { return shown.id; }

    void show(const achievements::Achievement& achievement) {
        if (achievement == shown) return;
        shown = achievement;
        badge.show(shown.badge_url);
        standing->set_text(shown.unlocked ? "Earned" : !shown.progress.empty() ? shown.progress : "Locked");
        standing->set_color(shown.unlocked ? theme::color::Success : theme::color::TextDim);
        title->set_color(shown.unlocked ? theme::color::Text : theme::color::TextA80);
    }

    void update_badge(ContextId context) { badge.update(context); }

protected:
    void process_event(const Event& event) override {
        if (event.type == EventType::Focus)
            set_style_enabled(focus_state, std::get<EventFocus>(event.variant).active);
    }
    std::string_view get_type_name() override { return "AchievementRow"; }

private:
    achievements::Achievement shown;
    Badge badge;
    Label *title = nullptr, *description = nullptr, *points = nullptr, *standing = nullptr;
    Style focus_style;
};

// A focused text field swallows every key, so Enter would do nothing and the menu's
// own keys could not leave the field. This sees the keys first, on their way down.
class FormKeys : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event& event) override;
};

class AchievementsPage;
AchievementsPage* page = nullptr;  // Exists only while its tab is the current one.

class AchievementsPage : public Element {
public:
    AchievementsPage(ResourceId id, Element* parent) : Element(id, parent) {
        auto context = get_current_context();
        set_display(Display::Flex);
        set_flex_direction(FlexDirection::Column);
        set_flex(1.0f, 1.0f, 100.0f);
        set_width(100.0f, Unit::Percent);
        set_height(100.0f, Unit::Percent);
        set_padding(24.0f);
        set_gap(16.0f);
        set_as_navigation_container(NavigationType::Vertical);
        create_form(context);
        create_player(context);
        static FormKeys keys;
        // Only focusable elements have an id, so find the page through a field in its form.
        node = context.get_document()->GetElementById(user->get_id())->GetParentNode()->GetParentNode();
        node->AddEventListener(Rml::EventId::Keydown, &keys, true);
        page = this;
        refresh(context);
    }
    ~AchievementsPage() override { page = nullptr; }

    // Returns whether the key was used here instead of by the text field.
    bool form_key(MenuAction action, const std::string& target, Rml::Event& event) {
        if (target != user->get_id() && target != password->get_id()) return false;
        switch (action) {
        case MenuAction::Accept:
            if (target == user->get_id()) password->focus();
            else submit_form();
            return true;
        case MenuAction::Back:
        case MenuAction::Toggle:
        case MenuAction::TabLeft:
        case MenuAction::TabRight:
            // Send it again from the page, outside the field.
            node->DispatchEvent(Rml::EventId::Keydown, event.GetParameters());
            return true;
        default:
            return false;  // The Apply key is also a letter.
        }
    }

    void refresh(ContextId context) {
        const uint64_t revision = achievements::revision();
        if (revision != shown_revision) {
            shown_revision = revision;
            show(context, achievements::snapshot());
        }
        for (auto* row : rows) row->update_badge(context);
    }

protected:
    std::string_view get_type_name() override { return "AchievementsPage"; }

private:
    void submit_form() {
        achievements::sign_in(user->get_text(), password->get_text());
        password->set_text("");
    }

    void create_form(ContextId context) {
        form = context.create_element<Container>(this, FlexDirection::Column, JustifyContent::FlexStart);
        form->set_as_navigation_container(NavigationType::Vertical);
        form->set_width(100.0f, Unit::Percent);
        form->set_max_width(720.0f);
        form->set_gap(12.0f);
        context.create_element<Label>(form, "Sign in to RetroAchievements", theme::Typography::Header3);
        auto* about = context.create_element<Label>(form,
            "Use your account from retroachievements.org. You earn achievements in casual mode. "
            "The game saves a sign-in key on this computer. It does not save your password.",
            theme::Typography::Body);
        about->set_color(theme::color::TextDim);
        context.create_element<Label>(form, "User name", theme::Typography::LabelSM);
        user = context.create_element<TextInput>(form);
        user->set_width(100.0f, Unit::Percent);
        context.create_element<Label>(form, "Password", theme::Typography::LabelSM);
        password = context.create_element<TextInput>(form, false);
        password->set_width(100.0f, Unit::Percent);
        auto* submit = context.create_element<Button>(form, "Sign in", ButtonStyle::Primary, ButtonSize::Medium);
        submit->add_pressed_callback([this] { submit_form(); });
        problem = context.create_element<Label>(form, theme::Typography::Body);
        problem->set_color(theme::color::Warning);
    }

    void create_player(ContextId context) {
        player = context.create_element<Container>(this, FlexDirection::Column, JustifyContent::FlexStart);
        player->set_as_navigation_container(NavigationType::Vertical);
        player->set_width(100.0f, Unit::Percent);
        player->set_flex(1.0f, 1.0f, 100.0f);
        player->set_min_height(0.0f);
        player->set_gap(16.0f);
        auto* top = context.create_element<Container>(player, FlexDirection::Row, JustifyContent::SpaceBetween);
        top->set_as_navigation_container(NavigationType::Horizontal);
        top->set_width(100.0f, Unit::Percent);
        top->set_flex_shrink(0.0f);
        top->set_align_items(AlignItems::Center);
        top->set_gap(16.0f);
        auto* words = context.create_element<Container>(top, FlexDirection::Column, JustifyContent::Center);
        words->set_flex(1.0f, 1.0f, 0.0f);
        words->set_min_width(0.0f);
        words->set_gap(4.0f);
        heading = context.create_element<Label>(words, theme::Typography::Header3);
        summary = context.create_element<Label>(words, theme::Typography::Body);
        notice = context.create_element<Label>(words, theme::Typography::Body);
        notice->set_color(theme::color::Warning);
        try_again = context.create_element<Button>(top, "Try again", ButtonStyle::Secondary, ButtonSize::Medium);
        try_again->set_flex_shrink(0.0f);
        try_again->add_pressed_callback(achievements::retry);
        leave = context.create_element<Button>(top, "Sign out", ButtonStyle::Tertiary, ButtonSize::Medium);
        leave->set_flex_shrink(0.0f);
        leave->add_pressed_callback(achievements::sign_out);
        list = context.create_element<ScrollContainer>(player, ScrollDirection::Vertical);
        list->set_as_navigation_container(NavigationType::Vertical);
        list->set_min_height(0.0f);
        list->set_padding_right(12.0f);
    }

    void show(ContextId context, const achievements::Snapshot& now) {
        const bool signed_out = now.status == Status::SignedOut;
        form->set_display(signed_out ? Display::Flex : Display::None);
        player->set_display(signed_out ? Display::None : Display::Flex);
        // The control that was just used is now hidden, so a controller needs a new one.
        if (was_signed_out && *was_signed_out != signed_out && get_cont_active()) {
            if (signed_out) user->focus();
            else leave->focus();
        }
        was_signed_out = signed_out;
        problem->set_text(now.message);
        problem->set_display(now.message.empty() ? Display::None : Display::Block);
        if (signed_out) { show_rows(context, {}); return; }

        size_t earned = 0;
        unsigned points = 0, total = 0;
        for (const auto& achievement : now.achievements) {
            total += achievement.points;
            if (!achievement.unlocked) continue;
            ++earned;
            points += achievement.points;
        }
        heading->set_text(now.user.empty() ? "RetroAchievements" : now.user);
        std::string state, warning;
        switch (now.status) {
        case Status::Unavailable: state = "Achievements are not available in this run of the game."; break;
        case Status::Connecting: state = "Connecting…"; break;
        case Status::NoSet: state = now.message; break;
        case Status::Offline:
            state = "Not connected. The game will keep trying.";
            warning = now.message;
            break;
        default:
            state = std::to_string(earned) + " of " + std::to_string(now.achievements.size()) +
                " earned · " + std::to_string(points) + " of " + std::to_string(total) + " points · Casual mode";
            if (!now.paused.empty()) warning = "Paused: " + now.paused + ".";
        }
        summary->set_text(state);
        notice->set_text(warning);
        notice->set_display(warning.empty() ? Display::None : Display::Block);
        try_again->set_display(now.status == Status::Offline ? Display::Flex : Display::None);
        leave->set_display(now.status == Status::Unavailable ? Display::None : Display::Flex);
        show_rows(context, now.achievements);
    }

    void show_rows(ContextId context, const std::vector<achievements::Achievement>& achievements) {
        bool same = achievements.size() == rows.size();
        for (size_t i = 0; same && i < rows.size(); ++i) same = rows[i]->id() == achievements[i].id;
        if (same) {
            for (size_t i = 0; i < rows.size(); ++i) rows[i]->show(achievements[i]);
            return;
        }
        rows.clear();
        list->clear_children();
        for (const auto& achievement : achievements)
            rows.push_back(context.create_element<AchievementRow>(list, achievement));
    }

    Rml::Element* node = nullptr;  // This page in the document.
    uint64_t shown_revision = 0;
    std::optional<bool> was_signed_out;
    Container *form = nullptr, *player = nullptr;
    TextInput *user = nullptr, *password = nullptr;
    Label *problem = nullptr, *heading = nullptr, *summary = nullptr, *notice = nullptr;
    Button *try_again = nullptr, *leave = nullptr;
    ScrollContainer* list = nullptr;
    std::vector<AchievementRow*> rows;
};

void FormKeys::ProcessEvent(Rml::Event& event) {
    const auto key = Rml::Input::KeyIdentifier(event.GetParameter<int>("key_identifier", 0));
    if (page && page->form_key(menu_action_mapping::menu_action_from_rml_key(key), event.GetTargetElement()->GetId(), event))
        event.StopImmediatePropagation();
}

// ---- Card ----

class ToastCard {
public:
    void tick() {
        const auto now = Clock::now();
        if (visible) {
            // Closing a menu can hide every context, including this one.
            const bool shown = is_context_shown(context);
            const bool interrupted = !pending->earned && achievements::earned_toast_waiting();
            if (shown && now < hide_at && !interrupted) return;
            if (shown) hide_context(context);
            visible = false;
            if (!shown && now < hide_at && !interrupted) { show(); return; }
            pending.reset();
        }
        if (!pending) {
            pending = achievements::take_toast();
            if (!pending) return;
            give_up_at = now + badge_wait;
        }
        // Without another context the frontend would never show its launcher.
        if (!ultramodern::is_game_started() && !is_context_capturing_input()) return;
        std::string src;
        const BadgeState badge = badge_source(pending->badge_url, src);
        if (badge == BadgeState::Waiting && now < give_up_at) return;
        build(badge == BadgeState::Ready ? src : "");
        hide_at = now + toast_time;
        show();
        if (pending->earned) achievements::chime::play();
    }

private:
    void build(const std::string& src) {
        if (context == ContextId::null()) {
            context = create_context();
            context.set_captures_input(false);
            context.set_captures_mouse(false);
            context.open();
            auto* root = context.get_root_element();
            root->set_pointer_events(PointerEvents::None);
            card = context.create_element<Container>(root, FlexDirection::Row, JustifyContent::FlexStart);
            card->set_position(Position::Absolute);
            card->set_top(32.0f);
            card->set_right(32.0f);
            card->set_width(560.0f);
            card->set_padding(16.0f);
            card->set_gap(16.0f);
            card->set_align_items(AlignItems::Center);
            card->set_background_color(theme::color::Background2);
            card->set_border_width(theme::border::width);
            card->set_border_color(theme::color::Primary);
            card->set_border_radius(theme::border::radius_md);
            // Menus come to the front when they take focus. Stay above them.
            context.get_document()->SetProperty("z-index", "100");
            context.close();
        }
        context.open();
        card->clear_children();
        if (!src.empty()) {
            auto* image = context.create_element<Image>(card, src);
            image->set_width(toast_badge_size);
            image->set_height(toast_badge_size);
            image->set_flex_shrink(0.0f);
        }
        auto* words = context.create_element<Container>(card, FlexDirection::Column, JustifyContent::Center);
        words->set_flex(1.0f, 1.0f, 0.0f);
        words->set_min_width(0.0f);
        words->set_gap(4.0f);
        context.create_element<Label>(words, pending->heading, theme::Typography::LabelSM)
            ->set_color(theme::color::Primary);
        context.create_element<Label>(words, pending->title, theme::Typography::LabelLG);
        if (!pending->detail.empty())
            context.create_element<Label>(words, pending->detail, theme::Typography::Body);
        context.close();
    }

    void show() {
        // Showing a document focuses it. Give the focus back to the open menu.
        auto* focused = context.get_document()->GetContext()->GetFocusElement();
        show_context(context, "");
        if (focused && is_context_capturing_input()) focused->Focus();
        visible = true;
    }

    ContextId context = ContextId::null();
    Container* card = nullptr;
    std::optional<achievements::Toast> pending;
    bool visible = false;
    Clock::time_point hide_at{}, give_up_at{};
};

ToastCard& toast_card() {
    static ToastCard card;
    return card;
}

} // namespace

void create_achievements_tab() {
    recompui::config::create_tab("Achievements", achievements_tab_id, [](ContextId context, Element* parent) {
        context.create_element<AchievementsPage>(parent);
    });
}

void tick_achievements_ui() {
    if (page) {
        auto context = config::get_config_context_id();
        const bool opened = context.open_if_not_already();
        page->refresh(context);
        if (opened) context.close();
    }
    toast_card().tick();
}

// The frontend is about to destroy every context, including the card's.
void shutdown_achievements_ui() {
    toast_card() = {};
    queued.clear();
}

#else
void create_achievements_tab() {}
void tick_achievements_ui() {}
void shutdown_achievements_ui() {}
#endif

} // namespace lambo::ui
