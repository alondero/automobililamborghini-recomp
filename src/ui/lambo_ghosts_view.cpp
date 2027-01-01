#include "lambo_ghosts_view.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

namespace lambo::ui {
namespace {

constexpr int kLines = 10;      // laps that fit on the page
enum Place { kSetting, kCourse, kFirstLap, kRace = kFirstLap + kLines, kImport, kExport, kDelete, kBack, kPlaces };

std::string number(const char* format, auto... values) {
    char text[96];
    std::snprintf(text, sizeof(text), format, values...);
    return text;
}
std::string escape(const std::string& text) { return Rml::StringUtilities::EncodeRml(text); }
std::string cell(const char* name, const std::string& text) { return std::string("<div class=\"") + name + "\">" + text + "</div>"; }
std::string upper(std::string text) {
    std::ranges::transform(text, text.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
    return text;
}
std::string course_title(const course::Key& key) {
    std::string title = course::title(key);
    // The game rate and the physics rate; docs/ghosts-and-replay.md.
    if (key.tick_rate != 30 && key.physics_rate == key.tick_rate) title += number(", %d Hz", key.tick_rate);
    else if (key.physics_rate != 30) title += number(", %d/%d Hz", key.tick_rate, key.physics_rate);
    return upper(title);
}
} // namespace

struct GhostsView::Impl : Rml::EventListener {
    Rml::ElementDocument* document;
    Rml::Element *stand, *hints;
    std::array<Rml::Element*, kPlaces> places{};
    GhostShelf shelf;
    std::vector<course::Key> courses;
    int course = 0, lap = 0, top = 0;   // the lap within its course, and the first one in the list
    int cursor = kSetting;
    bool sure = false;                  // DELETE was pressed once
    std::string message;
    GhostsAction action = GhostsAction::None;
    std::string shown_place, shown_hints;

    explicit Impl(Rml::ElementDocument* from) : document(from) {
        stand = document->QuerySelector(".stand");
        hints = document->QuerySelector(".hints");
        std::string lines;
        for (int i = 0; i < kLines; ++i) lines += "<div class=\"line place\" data-place=\"" + std::to_string(kFirstLap + i) + "\"/>";
        document->QuerySelector(".laps")->SetInnerRML(lines);
        Rml::ElementList found;
        document->QuerySelectorAll(found, ".place");
        for (Rml::Element* place : found) places[std::size_t(place->GetAttribute<int>("data-place", 0))] = place;
        for (const auto event : {Rml::EventId::Keydown, Rml::EventId::Click, Rml::EventId::Mousemove}) document->AddEventListener(event, this);
    }
    ~Impl() override {
        for (const auto event : {Rml::EventId::Keydown, Rml::EventId::Click, Rml::EventId::Mousemove}) document->RemoveEventListener(event, this);
    }

    std::vector<const ghost::Item*> laps() const {
        std::vector<const ghost::Item*> out;
        if (!courses.empty())
            for (const ghost::Item& item : shelf.items)
                if (item.header.course == courses[std::size_t(course)]) out.push_back(&item);
        return out;
    }
    const ghost::Item* current() const {
        const auto all = laps();
        return all.empty() ? nullptr : all[std::size_t(std::clamp(lap, 0, int(all.size()) - 1))];
    }
    bool is_chosen(const ghost::Item& item) const {
        const auto found = shelf.chosen.find(course::text(item.header.course));
        return shelf.setting == 2 && found != shelf.chosen.end() && found->second == item.path.filename().string();
    }

    void fill(GhostShelf next) {
        const course::Key at = courses.empty() ? course::Key{} : courses[std::size_t(course)];
        shelf = std::move(next);
        courses.clear();
        for (const ghost::Item& item : shelf.items)
            if (courses.empty() || courses.back() != item.header.course) courses.push_back(item.header.course);
        const auto found = std::ranges::find(courses, at);
        course = found == courses.end() ? 0 : int(found - courses.begin());
        lap = std::clamp(lap, 0, std::max(0, int(laps().size()) - 1));
        if (!usable(cursor)) cursor = kSetting;
        show();
    }

    bool usable(int place) const {
        if (place == kSetting || place == kBack) return true;
        if (place == kImport) return shelf.files;
        if (place == kCourse) return !courses.empty();
        if (place == kExport) return shelf.files && current();
        if (place == kRace || place == kDelete) return current() != nullptr;
        return place - kFirstLap < int(laps().size()) - top;
    }
    void go_to(int place) {
        cursor = place;
        sure = false;
        message.clear();
        if (cursor >= kFirstLap && cursor < kRace) lap = top + cursor - kFirstLap;
    }
    // Up and down go through the laps, then to the buttons as one line.
    void move(int direction) {
        const int count = int(laps().size());
        if (cursor >= kFirstLap && cursor < kRace) {
            const int next = lap + direction;
            if (next >= 0 && next < count) {
                top = std::clamp(top, next - kLines + 1, next);
                go_to(kFirstLap + next - top);
            } else {
                go_to(next < 0 ? int(kCourse) : int(kRace));
            }
        } else if (cursor >= kRace) {
            if (direction > 0) go_to(kSetting);
            else if (count) { top = std::max(0, count - kLines); go_to(kFirstLap + count - 1 - top); }
            else go_to(kSetting);
        } else if (cursor == kSetting) {
            if (direction < 0) go_to(kBack);
            else go_to(count ? int(kCourse) : shelf.files ? int(kImport) : int(kBack));
        } else if (direction < 0) {
            go_to(kSetting);
        } else {
            top = 0;
            go_to(kFirstLap);
        }
        show();
    }
    void across(int direction) {
        if (cursor >= kRace) {
            int next = cursor;
            do next = kRace + (next - kRace + direction + kPlaces - kRace) % (kPlaces - kRace); while (!usable(next));
            go_to(next);
        } else if (cursor == kSetting) {
            const int count = int(shelf.settings.size());
            if (count) shelf.setting = (shelf.setting + direction + count) % count;
            action = GhostsAction::Setting;
        } else if (cursor == kCourse) {
            course = (course + direction + int(courses.size())) % int(courses.size());
            lap = top = 0;
        }
        show();
    }
    void accept() {
        switch (cursor) {
        case kSetting: case kCourse: across(1); return;
        case kImport: action = GhostsAction::Import; break;
        case kExport: action = GhostsAction::Export; break;
        case kDelete:
            // The file is gone for good, so one press is not enough.
            if (std::exchange(sure, true)) { sure = false; action = GhostsAction::Delete; }
            break;
        case kBack: action = GhostsAction::Back; break;
        default: action = GhostsAction::Choose; break;
        }
        show();
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event == Rml::EventId::Keydown) {
            using namespace Rml::Input;
            // The same keys as on the quick race page, for a keyboard and a controller.
            switch (event.GetParameter<int>("key_identifier", 0)) {
            case KI_UP: move(-1); break;
            case KI_DOWN: move(1); break;
            case KI_LEFT: across(-1); break;
            case KI_RIGHT: across(1); break;
            case KI_RETURN: case KI_NUMPADENTER: accept(); break;
            case KI_ESCAPE: case KI_F15: action = GhostsAction::Back; break;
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
        if (cursor != at) { go_to(at); show(); }
        if (event != Rml::EventId::Click) return;
        if (step) across(step);
        else accept();
    }

    void show() {
        const auto all = laps();
        top = std::clamp(top, 0, std::max(0, int(all.size()) - kLines));
        const ghost::Item* now = current();
        for (int i = 0; i < kPlaces; ++i) {
            places[std::size_t(i)]->SetClass("selected", i == cursor);
            places[std::size_t(i)]->SetClass("gone", !usable(i));
        }
        document->QuerySelector(".setting .value")->SetInnerRML(shelf.setting >= 0 && shelf.setting < int(shelf.settings.size())
            ? escape(upper(shelf.settings[std::size_t(shelf.setting)])) : "");
        document->QuerySelector(".course .value")->SetInnerRML(courses.empty() ? "" : escape(course_title(courses[std::size_t(course)])));
        for (int i = 0; i < kLines && top + i < int(all.size()); ++i) {
            const ghost::Item& item = *all[std::size_t(top + i)];
            Rml::Element* line = places[std::size_t(kFirstLap + i)];
            line->SetInnerRML(cell("rank", std::to_string(top + i + 1)) + cell("time", ghost::time_text(item.header.ticks)) + cell("car", escape(item.header.car)) +
                cell("mark", is_chosen(item) ? "CHOSEN" : item.imported ? "IMPORTED" : ""));
            line->SetClass("now", now == &item);
        }
        document->QuerySelector(".nothing")->SetClass("gone", !all.empty());
        std::string about;
        if (now) {
            const auto row = [](const char* key, const std::string& value) { return value.empty() ? "" : "<div class=\"fact\">" + cell("name", key) + cell("figure", escape(value)) + "</div>"; };
            about = cell("big", ghost::time_text(now->header.ticks)) + cell("model", escape(now->header.car)) + row("DRIVER", now->header.driver) + row("HANDLING", upper(now->header.handling)) +
                row("SOURCE", now->imported ? "IMPORTED" : "YOUR OWN LAP");
        }
        document->QuerySelector(".about")->SetInnerRML(about);
        places[kRace]->SetInnerRML(now && is_chosen(*now) ? "RACE MY BEST LAP" : "RACE THIS LAP");
        places[kDelete]->SetInnerRML(sure ? "REALLY DELETE?" : "DELETE");
        document->QuerySelector(".message")->SetInnerRML(escape(message));
    }

    void place(Rml::Vector2i window) {
        const float height = float(window.y), used = std::min(float(window.x), height * 16 / 9);
        const std::string now = number("%d %d", window.x, window.y);
        if (now == shown_place) return;
        shown_place = now;
        // The page is laid out for at least 60 by 45 letters, like the quick race page.
        const float em = std::min(height / 45, used / 60);
        stand->SetProperty("left", number("%.2fpx", (float(window.x) - used) / 2));
        stand->SetProperty("top", number("%.2fpx", (height - 45 * em) / 2));
        stand->SetProperty("width", number("%.2fpx", used));
        stand->SetProperty("height", number("%.2fpx", 45 * em));
        stand->SetProperty("font-size", number("%.3fpx", em));
    }
};

GhostsView::GhostsView(Rml::ElementDocument* document) : impl_(std::make_unique<Impl>(document)) {}
GhostsView::~GhostsView() = default;

void GhostsView::open(GhostShelf shelf) {
    impl_->lap = impl_->top = 0;
    impl_->cursor = kSetting;
    impl_->sure = false;
    impl_->message.clear();
    impl_->action = GhostsAction::None;
    impl_->fill(std::move(shelf));
}
void GhostsView::refresh(GhostShelf shelf, const std::string& message) {
    impl_->message = message;
    impl_->fill(std::move(shelf));
}
void GhostsView::update(Rml::Vector2i window, const QuickRacePrompts& prompts) {
    impl_->place(window);
    const auto hint = [](const Prompt& prompt, const char* words) {
        std::string key = prompt_html(prompt);
        if (key.empty()) key = "<span class=\"prompt-name\">Not set</span>";
        return "<div class=\"hint\"><div class=\"hint-key\">" + key + "</div>" + words + "</div>";
    };
    const std::string hints = hint(prompts.choose, "Choose") + hint(prompts.back, "Back");
    if (hints != impl_->shown_hints) impl_->hints->SetInnerRML(impl_->shown_hints = hints);
}
GhostsAction GhostsView::take_action() { return std::exchange(impl_->action, GhostsAction::None); }
int GhostsView::setting() const { return impl_->shelf.setting; }
const ghost::Item* GhostsView::item() const { return impl_->current(); }

} // namespace lambo::ui
