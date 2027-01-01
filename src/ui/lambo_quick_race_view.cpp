#include "lambo_quick_race_view.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <utility>

#include "lambo_car_card.h"
#include "lambo_showroom_view.h"

namespace lambo::ui {
namespace {
using namespace quick_race;

constexpr int kStart = kRows, kBack = kRows + 1, kPlaces = kRows + 2;

std::string number(const char* format, auto... values) {
    char text[96];
    std::snprintf(text, sizeof(text), format, values...);
    return text;
}
std::string escape(const std::string& text) { return Rml::StringUtilities::EncodeRml(text); }
} // namespace

struct QuickRaceView::Impl : Rml::EventListener {
    Rml::ElementDocument* document;
    Rml::Element *stand, *hints;
    std::array<Rml::Element*, kPlaces> places{};
    std::array<Rml::Element*, kRows> values{};
    Setup setup;
    Limits limits;
    int cursor = kStart;
    QuickRaceAction action = QuickRaceAction::None;
    std::string shown_place, shown_hints;

    explicit Impl(Rml::ElementDocument* from) : document(from) {
        stand = document->QuerySelector(".stand");
        hints = document->QuerySelector(".hints");
        std::string rows;
        for (int i = 0; i < kRows; ++i)
            rows += "<div class=\"row place\" data-place=\"" + std::to_string(i) + "\"><div class=\"key\">" + title(Row(i)) +
                "</div><div class=\"less\" data-step=\"-1\">&lt;</div><div class=\"value\"/><div class=\"more\" data-step=\"1\">&gt;</div></div>";
        document->QuerySelector(".rows")->SetInnerRML(rows);
        Rml::ElementList found;
        document->QuerySelectorAll(found, ".row .value");
        std::copy_n(found.begin(), kRows, values.begin());
        found.clear();
        document->QuerySelectorAll(found, ".place");
        for (Rml::Element* place : found) places[std::size_t(place->GetAttribute<int>("data-place", 0))] = place;
        for (const auto event : {Rml::EventId::Keydown, Rml::EventId::Click, Rml::EventId::Mousemove}) document->AddEventListener(event, this);
        show();
    }
    ~Impl() override {
        for (const auto event : {Rml::EventId::Keydown, Rml::EventId::Click, Rml::EventId::Mousemove}) document->RemoveEventListener(event, this);
    }

    bool usable(int place) const { return place >= kRows || setup.enabled(Row(place), limits); }
    void move(int direction) {
        do cursor = (cursor + direction + kPlaces) % kPlaces; while (!usable(cursor));
        show();
    }
    void other_button() {
        cursor = cursor == kStart ? kBack : kStart;
        show();
    }
    void change(int direction) {
        if (cursor >= kRows) return;
        setup.step(Row(cursor), direction, limits);
        show();
    }
    void accept() {
        if (cursor == kStart) action = QuickRaceAction::Start;
        else if (cursor == kBack) action = QuickRaceAction::Back;
        else change(1);
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event == Rml::EventId::Keydown) {
            using namespace Rml::Input;
            // RecompFrontend translates the player's Apply and Back bindings
            // (keyboard and controller) to these canonical action keys before
            // RmlUi sees them. Up/Down/Left/Right come from arrow keys and the
            // controller D-pad or left stick.
            switch (event.GetParameter<int>("key_identifier", 0)) {
            case KI_UP: move(-1); break;
            case KI_DOWN: move(1); break;
            case KI_LEFT: if (cursor >= kRows) other_button(); else change(-1); break;
            case KI_RIGHT: if (cursor >= kRows) other_button(); else change(1); break;
            case KI_RETURN: case KI_NUMPADENTER: accept(); break;
            case KI_F: action = QuickRaceAction::Start; break;      // the frontend's Apply action
            case KI_ESCAPE: case KI_F15: action = QuickRaceAction::Back; break;
            default: return;
            }
            event.StopPropagation();
            return;
        }
        Rml::Element* place = event.GetTargetElement();
        int step = 0;
        while (place && !place->HasAttribute("data-place")) {
            step += place->GetAttribute<int>("data-step", 0);
            place = place->GetParentNode();
        }
        if (!place) return;
        const int at = place->GetAttribute<int>("data-place", 0);
        if (!usable(at)) return;
        if (cursor != at) { cursor = at; show(); }
        if (event != Rml::EventId::Click) return;
        if (step) change(step);
        else accept();
    }

    void show() {
        for (int i = 0; i < kPlaces; ++i) {
            places[std::size_t(i)]->SetClass("selected", i == cursor);
            places[std::size_t(i)]->SetClass("locked", !usable(i));
        }
        for (int i = 0; i < kRows; ++i) values[std::size_t(i)]->SetInnerRML(escape(setup.value(Row(i), limits)));
        const int category = setup.category(), level = setup.level();
        const auto* car = lambo::car_card::stats_for_category(category);
        const CarBadges* badges = car_badges(category);
        const std::string name = car->name;
        const std::size_t gap = name.find(' ');
        const auto fill = [&](const char* selector, const std::string& text) { document->QuerySelector(selector)->SetInnerRML(text); };
        fill(".maker", name.substr(0, gap));
        fill(".model", name.substr(gap + 1));
        std::string row;
        for (const char* badge : {badges->engine, badges->place, badges->drive}) row += std::string("<div class=\"badge\">") + badge + "</div>";
        fill(".badges", row);
        const int tenths = lambo::car_card::tenths_from_updates(car->updates_to_100_kmh[std::size_t(level)]);
        const std::array texts{number("%d HP", int(car->horsepower)), number("%d NM", int(car->torque_nm)),
            number("%d KM/H &#8226; %d MPH", int(car->top_kmh), int(car->top_mph)), number("%d.%d S", tenths / 10, tenths % 10)};
        Rml::ElementList figures, fills;
        document->QuerySelectorAll(figures, ".figure");
        document->QuerySelectorAll(fills, ".fill");
        for (std::size_t i = 0; i < texts.size(); ++i) {
            figures[i]->SetInnerRML(texts[i]);
            fills[i]->SetProperty("width", number("%.1f%%", 100 * car_bar(category, CarBar(i), level)));
        }
    }

    void place(Rml::Vector2i window) {
        const float height = float(window.y), used = std::min(float(window.x), height * 16 / 9);
        const std::string now = number("%d %d", window.x, window.y);
        if (now == shown_place) return;
        shown_place = now;
        // The page is laid out for at least 60 by 45 letters.
        const float em = std::min(height / 45, used / 60);
        stand->SetProperty("left", number("%.2fpx", (float(window.x) - used) / 2));
        stand->SetProperty("top", number("%.2fpx", (height - 45 * em) / 2));
        stand->SetProperty("width", number("%.2fpx", used));
        stand->SetProperty("height", number("%.2fpx", 45 * em));
        stand->SetProperty("font-size", number("%.3fpx", em));
    }
};

QuickRaceView::QuickRaceView(Rml::ElementDocument* document) : impl_(std::make_unique<Impl>(document)) {}
QuickRaceView::~QuickRaceView() = default;

void QuickRaceView::open(const Limits& limits) {
    impl_->limits = limits;
    impl_->setup.settle(limits);
    impl_->cursor = kStart;
    impl_->action = QuickRaceAction::None;
    impl_->show();
}
void QuickRaceView::update(Rml::Vector2i window, const QuickRacePrompts& prompts) {
    impl_->place(window);
    const auto hint = [](const Prompt& prompt, const char* words) {
        std::string key = prompt_html(prompt);
        if (key.empty()) key = "<span class=\"prompt-name\">Not set</span>";
        return "<div class=\"hint\"><div class=\"hint-key\">" + key + "</div>" + words + "</div>";
    };
    std::string hints = hint(prompts.choose, "Choose") + hint(prompts.start, "Start race") + hint(prompts.back, "Back");
    if (hints != impl_->shown_hints) {
        impl_->hints->SetInnerRML(impl_->shown_hints = hints);
    }
    impl_->hints->SetClass("off", false);
}
QuickRaceAction QuickRaceView::take_action() { return std::exchange(impl_->action, QuickRaceAction::None); }
Request QuickRaceView::request() const { return impl_->setup.request(); }

} // namespace lambo::ui
