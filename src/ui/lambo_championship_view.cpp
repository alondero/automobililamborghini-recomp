#include "lambo_championship_view.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>
#include <vector>

namespace lambo::ui {
namespace {
using namespace championship;

// The places that the player can choose: the rows of the plan, then the buttons.
enum Place { kBegin = kRows, kBuilderBack, kNext, kNew, kStandingsBack, kPlaces };

std::string number(const char* format, auto... values) {
    char text[96];
    std::snprintf(text, sizeof(text), format, values...);
    return text;
}
std::string escape(const std::string& text) { return Rml::StringUtilities::EncodeRml(text); }
std::string cell(const char* name, const std::string& text) { return std::string("<div class=\"") + name + "\">" + text + "</div>"; }
std::string ordinal(int place) {
    const int last = place % 10, teens = place / 10 % 10;
    return std::to_string(place) + (teens == 1 || last == 0 || last > 3 ? "TH" : std::array{"ST", "ND", "RD"}[std::size_t(last - 1)]);
}
} // namespace

struct ChampionshipView::Impl : Rml::EventListener {
    Rml::ElementDocument* document;
    Rml::Element *stand, *hints;
    std::array<Rml::Element*, kPlaces> places{};
    std::array<Rml::Element*, kRows> values{};
    Builder builder;
    Season season;
    Choices choices;
    std::string player;
    bool table = false;         // the standings are shown, not the plan
    int cursor = kBegin;
    ChampionshipAction action = ChampionshipAction::None;
    std::string shown_place, shown_hints;

    explicit Impl(Rml::ElementDocument* from) : document(from) {
        stand = document->QuerySelector(".stand");
        hints = document->QuerySelector(".hints");
        std::string rows;
        for (int i = 0; i < kRows; ++i)
            rows += std::string("<div class=\"row place") + (i >= int(Row::Round) ? " of-round" : "") + "\" data-place=\"" + std::to_string(i) + "\"><div class=\"key\">" +
                title(Row(i)) + "</div><div class=\"less\" data-step=\"-1\">&lt;</div><div class=\"value\"/><div class=\"more\" data-step=\"1\">&gt;</div></div>";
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

    bool usable(int place) const {
        if (!table) return place <= kBuilderBack;
        return place == kNew || place == kStandingsBack || (place == kNext && !season.finished());
    }
    void move(int direction) {
        do cursor = (cursor + direction + kPlaces) % kPlaces; while (!usable(cursor));
        show();
    }
    // Left and right change a row, and go along the buttons.
    void across(int direction) {
        if (cursor >= kRows) {
            do cursor = kRows + (cursor - kRows + direction + kPlaces - kRows) % (kPlaces - kRows); while (!usable(cursor));
        } else {
            builder.step(Row(cursor), direction, choices);
        }
        show();
    }
    void accept() {
        switch (cursor) {
        case kBegin: action = ChampionshipAction::Begin; break;
        case kNext: action = ChampionshipAction::NextRound; break;
        case kNew: turn_to(false); break;
        case kBuilderBack:
            if (season.started() || season.finished()) { turn_to(true); break; }
            [[fallthrough]];
        case kStandingsBack: action = ChampionshipAction::Back; break;
        default: across(1);
        }
    }
    void turn_to(bool standings) {
        table = standings;
        cursor = !table ? int(kBegin) : season.finished() ? int(kNew) : int(kNext);
        show();
    }
    void back() {
        cursor = table ? int(kStandingsBack) : int(kBuilderBack);
        accept();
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
            case KI_F:          // the frontend's Apply action
                if (!table) action = ChampionshipAction::Begin;
                else if (!season.finished()) action = ChampionshipAction::NextRound;
                break;
            case KI_ESCAPE: case KI_F15: back(); break;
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
        if (step) across(step);
        else accept();
    }

    void show() {
        stand->SetClass("standings", table);
        for (int i = 0; i < kPlaces; ++i) {
            places[std::size_t(i)]->SetClass("selected", i == cursor);
            places[std::size_t(i)]->SetClass("gone", i >= kRows && !usable(i));
        }
        const Plan& plan = table ? season.plan() : builder.plan();
        std::string heading = "CHAMPIONSHIP", list;
        if (table) {
            const auto standings = season.standings();
            heading = season.finished() ? "CHAMPION: " + entrant_name(standings.front().entrant, player)
                                        : number("AFTER ROUND %d OF %d", season.round(), int(plan.rounds.size()));
            std::string rows = "<div class=\"line titles\">" + cell("place-of", "") + cell("driver", "DRIVER") + cell("wins", "WINS") +
                cell("gained", "ROUND") + cell("points", "POINTS") + "</div>";
            for (const Standing& one : standings)
                rows += std::string("<div class=\"line") + (one.entrant == 0 ? " player" : "") + "\">" + cell("place-of", std::to_string(one.place)) +
                    cell("driver", escape(entrant_name(one.entrant, player))) + cell("wins", std::to_string(one.finishes[0])) +
                    cell("gained", one.gained ? "+" + std::to_string(one.gained) : "0") + cell("points", std::to_string(one.points)) + "</div>";
            document->QuerySelector(".table")->SetInnerRML(rows);
        } else {
            for (int i = 0; i < kRows; ++i) values[std::size_t(i)]->SetInnerRML(escape(builder.value(Row(i), choices)));
        }
        for (std::size_t i = 0; i < plan.rounds.size(); ++i) {
            const Round& round = plan.rounds[i];
            const int finish = table ? season.finish(int(i), 0) : 0;
            const bool now = table ? int(i) == season.round() : int(i) == builder.round();
            std::string weather = round.weather;
            std::ranges::transform(weather, weather.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
            list += std::string("<div class=\"round") + (now ? " now" : "") + "\">" + cell("count", std::to_string(i + 1)) + cell("course", escape(round_text(round))) +
                cell("rules", finish ? ordinal(finish) : number("%d %s, %s", round.laps, round.laps == 1 ? "LAP" : "LAPS", escape(weather).c_str())) + "</div>";
        }
        document->QuerySelector(".heading")->SetInnerRML(escape(heading));
        document->QuerySelector(".rounds")->SetInnerRML(list);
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

ChampionshipView::ChampionshipView(Rml::ElementDocument* document) : impl_(std::make_unique<Impl>(document)) {}
ChampionshipView::~ChampionshipView() = default;

void ChampionshipView::open(const Season& season, const Choices& choices, const std::string& player) {
    impl_->season = season;
    impl_->choices = choices;
    impl_->player = player;
    if (!season.plan().rounds.empty()) impl_->builder = Builder(season.plan());
    impl_->builder.settle(choices);
    impl_->action = ChampionshipAction::None;
    impl_->turn_to(season.started() || season.finished());
}
void ChampionshipView::update(Rml::Vector2i window, const QuickRacePrompts& prompts) {
    impl_->place(window);
    const auto hint = [](const Prompt& prompt, const char* words) {
        std::string key = prompt_html(prompt);
        if (key.empty()) key = "<span class=\"prompt-name\">Not set</span>";
        return "<div class=\"hint\"><div class=\"hint-key\">" + key + "</div>" + words + "</div>";
    };
    const bool over = impl_->table && impl_->season.finished();
    const std::string hints = hint(prompts.choose, "Choose") + (over ? "" : hint(prompts.start, "Start race")) + hint(prompts.back, "Back");
    if (hints != impl_->shown_hints) impl_->hints->SetInnerRML(impl_->shown_hints = hints);
}
ChampionshipAction ChampionshipView::take_action() { return std::exchange(impl_->action, ChampionshipAction::None); }
const Plan& ChampionshipView::plan() const { return impl_->builder.plan(); }

} // namespace lambo::ui
