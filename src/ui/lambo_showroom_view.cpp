#include "lambo_showroom_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

#include "lambo_canvas.h"
#include "lambo_car_card.h"

namespace lambo::ui {
namespace {
using lambo::car_card::CarStats;
using lambo::showroom::Item;

constexpr int kCars = 8, kBars = 4;
constexpr Ink kYellow{1.0f, 0.8f, 0.0f}, kRed{1.0f, 0.23f, 0.17f}, kEmpty{1, 1, 1, 0.16f};
constexpr std::array<CarBadges, kCars> kBadges{{
    {"V12", "MID ENGINE", "RWD"}, {"TWIN-TURBO FLAT-6", "REAR ENGINE", "AWD"}, {"V12", "MID ENGINE", "RWD"},
    {"V12", "MID ENGINE", "RWD"}, {"V12", "MID ENGINE", "RWD"}, {"QUAD-TURBO V12", "MID ENGINE", "AWD"},
    {"V10", "FRONT ENGINE", "RWD"}, {"FLAT-12", "MID ENGINE", "RWD"},
}};

// Higher is better.
float measure(const CarStats& car, CarBar bar, int difficulty) {
    switch (bar) {
    case CarBar::Power: return car.horsepower;
    case CarBar::Torque: return car.torque_nm;
    case CarBar::Speed: return car.top_kmh;
    default: return -float(car.updates_to_100_kmh[difficulty == 1]);
    }
}
float ease(double seconds, float settle) { return float(1.0 - std::exp(-std::max(0.0, seconds) / settle)); }
std::string number(const char* format, auto... values) {
    char text[64];
    std::snprintf(text, sizeof(text), format, values...);
    return text;
}
} // namespace

const CarBadges* car_badges(int category) { return category >= 0 && category < kCars ? &kBadges[std::size_t(category)] : nullptr; }

float car_bar(int category, CarBar bar, int difficulty) {
    const CarStats* car = lambo::car_card::stats_for_category(category);
    if (!car) return 0;
    float low = measure(*car, bar, difficulty), high = low;
    for (int i = 0; i < kCars; ++i) {
        const float value = measure(*lambo::car_card::stats_for_category(i), bar, difficulty);
        low = std::min(low, value);
        high = std::max(high, value);
    }
    return high > low ? 0.25f + 0.75f * (measure(*car, bar, difficulty) - low) / (high - low) : 1;
}

struct ShowroomView::Impl {
    Rml::ElementDocument* document;
    Rml::Element *stand, *controls, *engine, *rpm, *foot, *sprint;
    Canvas* revs;
    std::array<Rml::Element*, kBars> values{}, fills{};
    std::array<float, kBars> bars{};
    float needle = 0;                   // share of the redline
    std::string shown_controls, shown_car, shown_place, shown_hints;

    explicit Impl(Rml::ElementDocument* from) : document(from) {
        stand = find(".stand"); controls = find(".controls"); engine = find(".engine"); rpm = find(".rpm");
        foot = find(".foot"); sprint = find(".sprint");
        revs = static_cast<Canvas*>(find(".revs"));
        Rml::ElementList found;
        document->QuerySelectorAll(found, ".card .value");
        std::copy_n(found.begin(), kBars, values.begin());
        found.clear();
        document->QuerySelectorAll(found, ".card .fill");
        std::copy_n(found.begin(), kBars, fills.begin());
        revs->paint = [this](Painter& p) {
            constexpr int kBlocks = 22;
            const float step = p.size.x / kBlocks;
            for (int i = 0; i < kBlocks; ++i) {
                const float share = float(i + 1) / kBlocks, rise = 0.35f + 0.65f * share;
                const Ink lit = share > 0.88f ? kRed : kYellow;
                p.box({float(i) * step, p.size.y * (1 - rise)}, {(float(i) + 0.68f) * step, p.size.y}, 0.08f * p.em, needle >= share - 0.5f / kBlocks ? lit : kEmpty);
            }
        };
    }
    Rml::Element* find(const char* selector) { return document->QuerySelector(selector); }

    // The picture in the window, and the size of the letters in it.
    void place(float aspect, Rml::Vector2i window) {
        float width = float(window.x), height = float(window.y);
        if (aspect > 0) { width = std::min(width, height * aspect); height = std::min(height, width / aspect); }
        // The texts stay within 16:9 in a wider window.
        const float used = std::min(width, height * 16 / 9);
        const float em = std::min(height / 45, used / 60);
        const std::string now = number("%.1f %.1f %.1f %.3f", used, height, float(window.x), em);
        if (now == shown_place) return;
        shown_place = now;
        stand->SetProperty("left", number("%.2fpx", (float(window.x) - used) / 2));
        stand->SetProperty("top", number("%.2fpx", (float(window.y) - height) / 2));
        stand->SetProperty("width", number("%.2fpx", used));
        stand->SetProperty("height", number("%.2fpx", height));
        stand->SetProperty("font-size", number("%.3fpx", em));
        revs->redraw();
    }

    void car(const showroom::Snapshot& s) {
        const std::string now = number("%d %d %d %d %d", s.category, s.difficulty, int(s.mph), s.player, s.players);
        if (now == shown_car) return;
        shown_car = now;
        const CarStats* stats = lambo::car_card::stats_for_category(s.category);
        const CarBadges* badges = car_badges(s.category);
        if (!stats || !badges) return;
        const std::string name = stats->name;
        const std::size_t gap = name.find(' ');
        find(".maker")->SetInnerRML(name.substr(0, gap));
        find(".model")->SetInnerRML(name.substr(gap + 1));
        find(".chooser")->SetInnerRML(s.players > 1 ? number("PLAYER %d", s.player + 1) : std::string("CHOOSE YOUR CAR"));
        std::string row;
        for (const char* badge : {badges->engine, badges->place, badges->drive}) row += std::string("<div class=\"badge\">") + badge + "</div>";
        find(".badges")->SetInnerRML(row);
        const int column = s.difficulty == 1;
        const int tenths = lambo::car_card::tenths_from_updates((s.mph ? stats->updates_to_60_mph : stats->updates_to_100_kmh)[std::size_t(column)]);
        values[0]->SetInnerRML(number("%d HP", int(stats->horsepower)));
        values[1]->SetInnerRML(number("%d NM", int(stats->torque_nm)));
        values[2]->SetInnerRML(number("%d %s", int(s.mph ? stats->top_mph : stats->top_kmh), s.mph ? "MPH" : "KM/H"));
        values[3]->SetInnerRML(number("%d.%d S", tenths / 10, tenths % 10));
        sprint->SetInnerRML(s.mph ? "0-60 MPH" : "0-100 KM/H");
        foot->SetInnerRML(number("%d GEARS &#8226; %d RPM &#8226; %s", int(stats->gears), int(stats->rev_limit_rpm), column ? "EXPERT" : "NOVICE"));
    }

    void buttons(const showroom::Snapshot& s) {
        std::string now;
        for (std::size_t i = 0; i < s.items.size(); ++i) {
            const Item& item = s.items[i];
            if (item.kind == Item::Value) continue; // beside the button before it
            const bool arrow = item.kind != Item::Button;
            now += std::string("<div class=\"button") + (arrow ? " arrow" : "") + (item.selected ? " selected" : "") + (item.available ? "" : " locked") + "\">";
            if (arrow) now += std::string("<div class=\"words\">") + (item.kind == Item::Previous ? "&lt;&lt;" : "&gt;&gt;") + "</div>";
            else now += "<div class=\"words\">" + item.text + "</div>";
            if (i + 1 < s.items.size() && s.items[i + 1].kind == Item::Value) now += "<div class=\"choice\">" + s.items[i + 1].text + "</div>";
            now += "</div>";
        }
        if (now != shown_controls) controls->SetInnerRML(shown_controls = now);

        // In the colours of an N64 controller: on a keyboard other keys do these things.
        const auto hint = [](const std::string& kind, const std::string& face, const char* words) {
            return "<div class=\"hint\"><div class=\"pad pad-" + kind + "\">" + face + "</div><div class=\"does\">" + words + "</div></div>";
        };
        std::string cluster;
        for (const char* side : {"up", "down", "left", "right"}) cluster += std::string("<div class=\"dot ") + side + "\"/>";
        std::string hints = hint("c", cluster + "<div class=\"letter\">C</div>", "Look around") + hint("z", "Z", "Close-up");
        if (s.engine_offered) hints += hint("r", "R", "Rev the engine");
        hints += hint("b", "B", "Back");
        if (hints != shown_hints) find(".hints")->SetInnerRML(shown_hints = hints);
    }
};

ShowroomView::ShowroomView(Rml::ElementDocument* document) : impl_(std::make_unique<Impl>(document)) {}
ShowroomView::~ShowroomView() = default;

void ShowroomView::update(const showroom::Snapshot& s, float picture_aspect, Rml::Vector2i window, double seconds) {
    Impl& v = *impl_;
    v.place(picture_aspect, window);
    v.car(s);
    v.buttons(s);
    v.stand->SetProperty("opacity", number("%.3f", s.shown));
    for (int i = 0; i < kBars; ++i) {
        const float wanted = s.shown < 0.5f ? 0 : car_bar(s.category, CarBar(i), s.difficulty);
        const float next = std::abs(wanted - v.bars[std::size_t(i)]) < 0.002f ? wanted : v.bars[std::size_t(i)] + (wanted - v.bars[std::size_t(i)]) * ease(seconds, 0.12f);
        if (next == v.bars[std::size_t(i)]) continue;
        v.bars[std::size_t(i)] = next;
        v.fills[std::size_t(i)]->SetProperty("width", number("%.2f%%", next * 100));
    }
    v.engine->SetClass("off", s.rpm <= 0);
    if (s.rpm > 0) {
        v.needle += (s.rpm / std::max(1.0f, s.redline) - v.needle) * ease(seconds, 0.03f);
        const std::string rpm = number("%d", int(s.rpm / 50) * 50);
        if (v.rpm->GetInnerRML() != rpm) v.rpm->SetInnerRML(rpm);
        v.revs->redraw();
    } else {
        v.needle = 0;
    }
}

} // namespace lambo::ui
