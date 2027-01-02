#include "lambo_race_hud_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

#include "lambo_canvas.h"
#include "lambo_race_hud_model.h"
#include "../guest/race_words.h"

namespace lambo::ui {
namespace {

using namespace lambo::race_hud;
using Rml::Vector2f;

constexpr float kPi = 3.14159265f;
constexpr int kRows = 8, kSplitRows = 4, kNumerals = 12;
constexpr Ink kWhite{0.96f, 0.97f, 0.98f}, kGrey{0.60f, 0.64f, 0.68f}, kYellow{1.0f, 0.8f, 0.0f}, kRed{1.0f, 0.23f, 0.17f};
constexpr Ink kGreen{0.18f, 0.82f, 0.48f}, kAmber{1.0f, 0.62f, 0.1f}, kDark{0.035f, 0.043f, 0.06f}, kBlue{0.35f, 0.72f, 1.0f};
constexpr std::array<Ink, race::kPlayers> kPlayerInk{kYellow, kBlue, kGreen, Ink{1.0f, 0.45f, 0.75f}};

struct Notice { const char* words; const char* tone; };
// The words of large_words in guest/race_text.h that a race shows.
Notice notice_text(int number) {
    switch (number) {
    case NOTICE_TURN_AROUND: return {"TURN AROUND", "bad"};
    case NOTICE_WRONG_WAY: return {"WRONG WAY", "bad"};
    case NOTICE_LAP_RECORD: return {"LAP RECORD", "good"};
    case NOTICE_GET_READY: return {"GET READY", ""};
    case NOTICE_BEST_LAP: return {"BEST LAP", "good"};
    case NOTICE_WINNER: return {"WINNER", "care"};
    case NOTICE_CHECKPOINT: return {"CHECKPOINT", "good"};
    case NOTICE_FINISH: return {"FINISH", "care"};
    case NOTICE_GAME_OVER: return {"GAME OVER", "bad"};
    case NOTICE_RETIRE: return {"RETIRED", "bad"};
    case NOTICE_LAST_LAP: return {"LAST LAP", "care"};
    case NOTICE_WORN_TIRES: return {"TYRES WORN", "care"};
    case NOTICE_FUEL_LOW: return {"FUEL LOW", "care"};
    case NOTICE_ALMOST_EMPTY: return {"ALMOST EMPTY", "bad"};
    default: return {nullptr, ""};
    }
}
// In the order of the pause menu's entries in guest/hud_dispatch.h.
constexpr std::array<const char*, 8> kPauseWords{"CONTINUE", "RESTART RACE", "RETIRE", "VIEW CARS", "CHANGE SPLIT", "WATCH REPLAY", "QUIT RACE", "PHOTO MODE"};
constexpr std::array<std::size_t, 8> kPauseOrder{0, 1, 2, 3, 4, 5, 7, 6}; // as they are seen

const char* ordinal(int place) {
    if (place % 100 >= 11 && place % 100 <= 13) return "TH";
    switch (place % 10) { case 1: return "ST"; case 2: return "ND"; case 3: return "RD"; default: return "TH"; }
}

std::string em(float value) { return std::to_string(value) + "em"; }

// How far to go toward a target in this frame.
float ease(double seconds, float settle) { return float(1.0 - std::exp(-std::max(0.0, seconds) / settle)); }

// Writes to the document only what changed: every write makes RmlUi lay it out again.
class Writer {
public:
    void text(Rml::Element* element, const std::string& value) {
        auto& known = texts_[element];
        if (known.set && !known.raw && known.value == value) return;
        known = {value, true, false};
        element->SetInnerRML(Rml::StringUtilities::EncodeRml(value));
    }
    void rml(Rml::Element* element, const std::string& value) {
        auto& known = texts_[element];
        if (known.set && known.raw && known.value == value) return;
        known = {value, true, true};
        element->SetInnerRML(value);
    }
    void flag(Rml::Element* element, const char* name, bool on) {
        if (element->IsClassSet(name) != on) element->SetClass(name, on);
    }
    void show(Rml::Element* element, bool on) { flag(element, "off", !on); }
    void property(Rml::Element* element, const char* name, const std::string& value) {
        auto& known = properties_[element][name];
        if (known == value) return;
        known = value;
        element->SetProperty(name, value);
    }
private:
    struct Text { std::string value; bool set = false; bool raw = false; };
    std::unordered_map<Rml::Element*, Text> texts_;
    std::unordered_map<Rml::Element*, std::unordered_map<std::string, std::string>> properties_;
};

struct Dot { bool seen = false; float x = 0, z = 0, fx = 0, fz = 1; };
using Dots = std::array<Dot, race::kCars>;

struct Row { Rml::Element *row, *place, *name, *gap; };

// What the arrow in the middle stands for. The picture counts from 0, as in the game.
struct Sign {
    enum Kind { None, Curve, PitLane } kind = None;
    int picture = 0;
    bool operator==(const Sign&) const = default;
};
Sign sign_of(const race::Snapshot& snapshot, const race::Player& player) {
    // Left and right, and three curves of each: the mirror changes the two halves.
    const auto seen = [&](int picture, int half) { return snapshot.mirrored ? (picture + half) % (half * 2) : picture; };
    if (player.pit_sign > 0 && snapshot.pit_stops) return {Sign::PitLane, seen(player.pit_sign - 1, 1)};
    if (player.turn_sign > 0) return {Sign::Curve, seen(player.turn_sign - 1, 3)};
    return {};
}

constexpr float kDialFrom = 0.75f * kPi, kDialSweep = 1.5f * kPi;

struct Pane {
    Rml::Element* root = nullptr;
    int player = 0;
    bool spectator = false;
    std::vector<Row> rows;
    std::vector<Rml::Element*> numerals;
    DeltaTracker delta;

    // What the canvases draw.
    race::Snapshot* snapshot = nullptr;
    const Dots* dots = nullptr;
    const Dot* ghost = nullptr;
    float rpm = 0, throttle = 0, brake = 0;
    int thousands = 0, lamps = -1;
    Sign sign;
    double blink = 0;
    std::uint32_t course = 0;
    std::uint64_t still = 0; // what the slow canvases last drew

    Rml::Element* find(const char* name) const {
        Rml::Element* element = root->QuerySelector("." + std::string(name));
        RMLUI_ASSERT(element);
        return element;
    }
    Canvas* canvas(const char* name) const { return static_cast<Canvas*>(find(name)); }
    const race::Player& self() const { return snapshot->player[std::size_t(player)]; }

    void draw_dial(Painter& p) const {
        const Vector2f center = p.size / 2;
        const float radius = p.size.x * 0.455f, band = p.em * 0.8f;
        const float full = float(std::max(1, thousands)) * 1000.0f;
        const auto angle = [&](float rpm_at) { return kDialFrom + kDialSweep * std::clamp(rpm_at / full, 0.0f, 1.0f); };
        const float red = float(self().shift_speed);
        p.disc(center, radius + band * 0.9f, kDark.fade(0.62f));
        p.arc(center, radius, band, kDialFrom, kDialFrom + kDialSweep, kWhite.fade(0.12f));
        if (red > 0) p.arc(center, radius, band, angle(red), kDialFrom + kDialSweep, kRed.fade(0.55f));
        const bool over = red > 0 && rpm >= red * 0.985f;
        const Ink head = over ? kRed : kYellow;
        p.arc(center, radius, band, kDialFrom, angle(rpm), over ? kRed.fade(0.5f) : kWhite.fade(0.35f), head);
        const auto spoke = [&](float at, float inner, float outer, float width, const Ink& ink) {
            const Vector2f way(std::cos(at), std::sin(at));
            const Vector2f ends[2] = {center + way * inner, center + way * outer};
            p.line(ends, width, ink);
        };
        for (int i = 0; i <= thousands * 2; ++i) {
            const bool whole = i % 2 == 0;
            const float at = float(i) * 500.0f;
            spoke(angle(at), radius - band * (whole ? 1.35f : 1.0f), radius - band * 0.62f, p.em * (whole ? 0.14f : 0.08f),
                  (red > 0 && at >= red ? kRed : kWhite).fade(whole ? 0.95f : 0.5f));
        }
        spoke(angle(rpm), radius - band * 1.5f, radius + band * 0.6f, p.em * 0.24f, kWhite);
        // Pedals, in the gap of the dial.
        const float from = kPi / 2, reach = kPi / 5, gap = 0.03f, thin = p.em * 0.42f;
        p.arc(center, radius, thin, from - reach, from - gap, kWhite.fade(0.16f));
        p.arc(center, radius, thin, from + gap, from + reach, kWhite.fade(0.16f));
        p.arc(center, radius, thin, from - gap - (reach - gap) * throttle, from - gap, kGreen);
        p.arc(center, radius, thin, from + gap, from + gap + (reach - gap) * brake, kRed);
        // Shift lights.
        const ShiftLights lights = shift_lights(int(rpm), self().shift_speed);
        const bool lit = !lights.flash || std::fmod(blink, 0.12) < 0.07;
        const float wide = p.em * 1.35f, tall = p.em * 0.5f, step = p.em * 1.65f;
        for (int i = 0; i < kShiftLights; ++i) {
            const Vector2f low(center.x + (float(i) - float(kShiftLights) / 2) * step + (step - wide) / 2, p.size.y * 0.235f);
            const Ink ink = lights.flash ? kBlue : i < 2 ? kGreen : i < 4 ? kAmber : kRed;
            p.box(low, low + Vector2f(wide, tall), tall / 2, i < lights.lit && lit ? ink : kWhite.fade(0.13f));
        }
    }

    MapFit fit(const Painter& p) const { return MapFit(*snapshot->course, p.size.x, p.size.y, p.em * 0.9f, snapshot->mirrored); }
    // Left and right of the map and the radar.
    float across() const { return snapshot->mirrored ? -1.0f : 1.0f; }

    void draw_course(Painter& p) const {
        if (!snapshot->course) return;
        const MapFit place = fit(p);
        const auto path = [&](const std::vector<race::CoursePoint>& from) {
            std::vector<Vector2f> to;
            for (const auto& point : from) {
                const auto at = place(point.x, point.z);
                if (to.empty() || std::hypot(at.x - to.back().x, at.z - to.back().y) > 0.75f) to.push_back({at.x, at.z});
            }
            return to;
        };
        auto line = path(snapshot->course->line);
        while (line.size() > 2 && std::hypot(line.front().x - line.back().x, line.front().y - line.back().y) < 0.75f) line.pop_back();
        for (const auto& pit : snapshot->course->pits) p.line(path(pit), p.em * 0.14f, kWhite.fade(0.45f));
        p.line(line, p.em * 0.72f, kDark.fade(0.72f), true);
        p.line(line, p.em * 0.34f, kWhite.fade(0.92f), true);
        const auto& course = *snapshot->course;
        const auto at = place(course.finish.x, course.finish.z);
        const Vector2f road(course.finish_along.z * across(), -course.finish_along.x); // on the screen, x and z both turn around
        const Vector2f ends[2] = {Vector2f(at.x, at.z) - road * p.em * 0.55f, Vector2f(at.x, at.z) + road * p.em * 0.55f};
        p.line(ends, p.em * 0.26f, kRed);
    }

    void draw_cars(Painter& p) const {
        if (!snapshot->course) return;
        const MapFit place = fit(p);
        const auto spot = [&](int car, float radius, const Ink& ink, bool arrow) {
            const Dot& dot = (*dots)[std::size_t(car)];
            const auto at = place(dot.x, dot.z);
            const Vector2f center(at.x, at.z), ahead = Vector2f(-dot.fx * across(), -dot.fz), side(-ahead.y, ahead.x);
            if (!arrow) {
                p.disc(center, radius + p.em * 0.12f, kDark);
                p.disc(center, radius, ink);
                return;
            }
            const auto shape = [&](float size) {
                return std::array<Vector2f, 3>{center + ahead * size * 1.35f, center - ahead * size * 0.8f + side * size, center - ahead * size * 0.8f - side * size};
            };
            p.convex(shape(radius + p.em * 0.2f), kDark);
            p.convex(shape(radius), ink);
        };
        if (snapshot->ghost.present) {
            const auto at = place(ghost->x, ghost->z);
            p.disc({at.x, at.z}, p.em * 0.44f, kDark.fade(0.6f));
            p.disc({at.x, at.z}, p.em * 0.34f, Ink{0.62f, 0.86f, 1.0f}); // paler than any car
        }
        const auto order = race_order(*snapshot);
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const race::Car& car = snapshot->cars[std::size_t(*it)];
            if (car.channel >= race::kFirstComputerChannel) spot(*it, p.em * 0.30f, *it == order.front() ? kGreen : Ink{0.78f, 0.82f, 0.88f}, false);
        }
        for (int i = snapshot->players - 1; i >= 0; --i)
            if (i != player) if (const int car = snapshot->player[std::size_t(i)].car; car >= 0) spot(car, p.em * 0.55f, kPlayerInk[std::size_t(i)], true);
        if (!spectator) if (self().car >= 0) spot(self().car, p.em * 0.72f, kPlayerInk[std::size_t(player)], true);
    }

    void draw_radar(Painter& p) const {
        const auto blips = radar(*snapshot, self().car);
        float strength = 0;
        for (const Blip& blip : blips) strength = std::max(strength, blip.strength);
        if (!(strength > 0)) return;
        const Vector2f center = p.size / 2;
        const float radius = p.size.x * 0.48f, reach = radius * 0.86f;
        p.disc(center, radius, kDark.fade(0.62f * strength));
        for (float ring : {0.5f, 0.98f}) p.arc(center, radius * ring, 1.0f, 0, 2 * kPi, kWhite.fade(0.22f * strength));
        // A car is about 4.5 by 2 metres.
        const float metre = reach / kRadarMetres;
        const auto car = [&](Vector2f at, float angle, const Ink& ink) {
            const Vector2f ahead(std::sin(angle), -std::cos(angle)), side(-ahead.y, ahead.x);
            const Vector2f l = ahead * metre * 2.25f, w = side * metre;
            const Vector2f body[5] = {at + l, at + l * 0.6f + w, at - l + w, at - l - w, at + l * 0.6f - w};
            p.convex(body, ink);
        };
        for (const Blip& blip : blips) {
            const float distance = std::hypot(blip.x, blip.y);
            const bool beside = std::fabs(blip.y) < 0.3f && distance < 0.45f;
            const Ink ink = beside ? kRed : distance < 0.6f ? kAmber : kWhite;
            if (beside) {
                const float middle = blip.x > 0 ? 0.0f : kPi;
                p.arc(center, radius * 0.92f, radius * 0.12f, middle - 0.55f, middle + 0.55f, kRed.fade(0.8f * blip.strength));
            }
            car(center + Vector2f(blip.x, -blip.y) * reach, blip.angle, ink.fade(blip.strength));
        }
        car(center, 0, kYellow.fade(strength));
    }

    static Ink condition(float share) { return share > 0.5f ? mix(kAmber, kGreen, share * 2 - 1) : mix(kRed, kAmber, share * 2); }

    void draw_tires(Painter& p) const {
        const float w = p.size.x, h = p.size.y;
        const Vector2f body[5] = {{w * 0.5f, h * 0.02f}, {w * 0.68f, h * 0.2f}, {w * 0.68f, h * 0.96f}, {w * 0.32f, h * 0.96f}, {w * 0.32f, h * 0.2f}};
        p.convex(body, kWhite.fade(0.2f));
        // Wheels: front left, front right, rear right, rear left, as the game keeps them.
        const Vector2f kPlace[4] = {{0.18f, 0.24f}, {0.82f, 0.24f}, {0.82f, 0.76f}, {0.18f, 0.76f}};
        for (std::size_t i = 0; i < 4; ++i) {
            const Vector2f at(kPlace[i].x * w, kPlace[i].y * h), half(w * 0.1f, h * 0.17f);
            p.box(at - half, at + half, w * 0.05f, condition(self().tire[i]));
        }
    }
    void draw_bar(Painter& p, float share, const Ink& ink) const {
        p.box({0, 0}, p.size, p.size.y / 2, kWhite.fade(0.14f));
        if (share > 0.01f) p.box({0, 0}, {std::max(p.size.y, p.size.x * share), p.size.y}, p.size.y / 2, ink);
    }

    void draw_lamps(Painter& p) const {
        const float radius = p.size.y * 0.36f, step = p.size.x / 3;
        p.box({0, 0}, p.size, p.size.y * 0.2f, kDark.fade(0.8f));
        for (int i = 0; i < 3; ++i) {
            const Vector2f at(step * (float(i) + 0.5f), p.size.y / 2);
            const bool go = lamps > 3, lit = go || i < lamps;
            const Ink ink = go ? kGreen : kRed;
            if (lit) p.disc(at, radius * 1.18f, ink.fade(0.3f));
            p.disc(at, radius, lit ? ink : kWhite.fade(0.1f));
        }
    }

    void draw_sign(Painter& p) const {
        // One to three arrowheads, by how sharp the curve is.
        const bool pit = sign.kind == Sign::PitLane;
        const int heads = pit ? 1 : sign.picture % 3 + 1;
        const float way = pit ? (sign.picture == 0 ? -1.0f : 1.0f) : (sign.picture < 3 ? 1.0f : -1.0f);
        const float tall = p.size.y * 0.4f, step = p.em * 1.5f;
        for (int i = 0; i < heads; ++i) {
            const float x = p.size.x / 2 + (float(i) - float(heads - 1) / 2) * step;
            const Vector2f points[3] = {{x - way * tall * 0.45f, p.size.y / 2 - tall}, {x + way * tall * 0.45f, p.size.y / 2}, {x - way * tall * 0.45f, p.size.y / 2 + tall}};
            p.line(points, p.em * 0.95f, kDark.fade(0.7f));
            p.line(points, p.em * 0.6f, pit ? kYellow : heads == 3 ? kRed : heads == 2 ? kAmber : kWhite);
        }
    }

    void draw_pit(Painter& p) const {
        const race::Pit& pit = self().pit;
        const float h = p.size.y;
        if (pit.stage == race::Pit::Tires) {
            for (int i = 0; i < 4; ++i) {
                const float step = p.size.x / 4;
                const Vector2f low(step * float(i) + p.em * 0.4f, h * 0.3f), high(step * float(i + 1) - p.em * 0.4f, h * 0.7f);
                const float share = pit.fitted[std::size_t(i)] ? 1.0f : pit.turns;
                p.box(low, high, (high.y - low.y) / 2, kWhite.fade(0.14f));
                if (share > 0.02f) p.box(low, {std::max(low.x + high.y - low.y, low.x + (high.x - low.x) * share), high.y}, (high.y - low.y) / 2,
                                         pit.fitted[std::size_t(i)] ? kGreen : kYellow);
            }
            return;
        }
        // Above, the pressure against its limit. Below, the tank.
        const float split = h * 0.45f;
        p.box({0, 0}, {p.size.x, split}, split / 2, kWhite.fade(0.14f));
        const float limit = p.size.x * pit.limit;
        p.box({std::min(limit, p.size.x - split), 0}, {p.size.x, split}, split / 2, kRed.fade(0.35f));
        if (pit.pressure > 0.01f) p.box({0, 0}, {std::max(split, p.size.x * pit.pressure), split}, split / 2, pit.spilling || pit.pressure > pit.limit ? kRed : kYellow);
        const Vector2f mark[2] = {{limit, -p.em * 0.15f}, {limit, split + p.em * 0.15f}};
        p.line(mark, p.em * 0.2f, kWhite);
        p.box({0, h * 0.62f}, p.size, h * 0.19f, kWhite.fade(0.14f));
        if (pit.tank > 0.01f) p.box({0, h * 0.62f}, {std::max(h * 0.38f, p.size.x * pit.tank), h}, h * 0.19f, kGreen);
    }
};

} // namespace

struct RaceHudView::Impl {
    Rml::ElementDocument* document;
    Writer writer;
    GapTracker gaps;
    race::Snapshot snapshot;
    Dots dots;
    Dot ghost;
    std::array<Pane, race::kPlayers> panes;
    std::array<Rml::Element*, 8> pause_entries{};
    Rml::Element *pause = nullptr, *shade = nullptr;
    std::uint64_t seen_update = 0;
    int race = 0;
    double blink = 0;

    explicit Impl(Rml::ElementDocument* doc) : document(doc) {
        Rml::Element* first = doc->QuerySelector(".pane");
        for (std::size_t i = 0; i < panes.size(); ++i) {
            Rml::Element* root = i == 0 ? first : doc->InsertBefore(first->Clone(), doc->QuerySelector(".shade"));
            panes[i].root = root;
        }
        // After the copies, so that no copy gets the rows of another one.
        for (std::size_t i = 0; i < panes.size(); ++i) build(panes[i], int(i));
        pause = doc->QuerySelector(".pause");
        shade = doc->QuerySelector(".shade");
        for (const std::size_t i : kPauseOrder) {
            auto entry = doc->CreateElement("div");
            entry->SetClass("pause-entry", true);
            entry->SetInnerRML(std::string("<div class=\"words\">") + kPauseWords[i] + "</div>");
            pause_entries[i] = pause->AppendChild(std::move(entry));
        }
    }

    void build(Pane& pane, int index) {
        pane.player = index;
        pane.snapshot = &snapshot;
        pane.dots = &dots;
        pane.ghost = &ghost;
        Rml::Element* tower = pane.find("tower");
        for (int i = 0; i < kRows; ++i) {
            auto made = document->CreateElement("div");
            made->SetClass("row", true);
            made->SetInnerRML("<div class=\"row-place\"/><div class=\"row-name\"/><div class=\"row-gap\"/>");
            Rml::Element* row = tower->AppendChild(std::move(made));
            pane.rows.push_back({row, row->GetChild(0), row->GetChild(1), row->GetChild(2)});
        }
        Rml::Element* numerals = pane.find("numerals");
        for (int i = 0; i < kNumerals; ++i) {
            auto made = document->CreateElement("div");
            made->SetClass("numeral", true);
            made->SetInnerRML(std::to_string(i));
            pane.numerals.push_back(numerals->AppendChild(std::move(made)));
        }
        const auto connect = [&](const char* name, void (Pane::*draw)(Painter&) const) {
            pane.canvas(name)->paint = [&pane, draw](Painter& p) { (pane.*draw)(p); };
        };
        connect("tach", &Pane::draw_dial);
        connect("course", &Pane::draw_course);
        connect("cars", &Pane::draw_cars);
        connect("radar", &Pane::draw_radar);
        connect("wear-tires", &Pane::draw_tires);
        connect("lamps", &Pane::draw_lamps);
        connect("sign", &Pane::draw_sign);
        connect("pit-gauge", &Pane::draw_pit);
        pane.canvas("fuel")->paint = [&pane](Painter& p) {
            const float fuel = pane.self().fuel / 100.0f;
            pane.draw_bar(p, fuel, Pane::condition(std::min(1.0f, fuel * 2)));
        };
    }

    struct Box { float x, y, w, h; };

    // Where the game draws the view of each player.
    static Box view_box(const race::Snapshot& s, int index, float w, float h) {
        if (s.players == 1) return {0, 0, w, h};
        if (s.players == 2) return s.side_by_side ? Box{index * w / 2, 0, w / 2, h} : Box{0, index * h / 2, w, h / 2};
        return {float(index % 2) * w / 2, float(index / 2) * h / 2, w / 2, h / 2};
    }

    static constexpr float kLampsTop = 9; // the highest of the middle parts, in race_hud.rcss

    void place(Pane& pane, int index, const RaceHudOptions& options, Rml::Vector2i window) {
        float w = float(window.x), h = float(window.y), left = 0, top = 0;
        if (options.picture_aspect > 0.1f) {
            const float picture_w = std::min(w, h * options.picture_aspect), picture_h = std::min(h, w / options.picture_aspect);
            left = (w - picture_w) / 2;
            top = (h - picture_h) / 2;
            w = picture_w;
            h = picture_h;
        }
        const Box box = view_box(snapshot, index, w, h);
        const bool split = snapshot.players > 1;
        // On a very wide screen the corners would be out of sight.
        const float used = split ? box.w : std::min(box.w, box.h * 2.4f);
        const float size = split ? std::min({box.h / 29.0f, box.w / 46.0f, h * 15 / 1080}) : std::min({box.h / 40.0f, box.w / 62.0f, std::max(h * 16 / 1080, 10.0f)});
        const auto px = [](float value) { return std::to_string(int(std::lround(value))) + "px"; };
        writer.property(pane.root, "left", px(left + box.x + (box.w - used) / 2));
        writer.property(pane.root, "top", px(top + box.y));
        writer.property(pane.root, "width", px(used));
        writer.property(pane.root, "height", px(box.h));
        writer.property(pane.root, "font-size", std::to_string(size) + "px");
        writer.flag(pane.root, "split", split);
        writer.flag(pane.root, "narrow", snapshot.players == 2 && snapshot.side_by_side);
        // The rear-view mirror has the top of the middle; what belongs there moves down.
        const bool mirror = !split && options.mirror_bottom > 0;
        const float down = mirror ? std::max(0.0f, options.mirror_bottom * box.h / size - kLampsTop) : 0.0f;
        writer.flag(pane.root, "mirror", mirror);
        for (const char* part : {"lamps", "notice", "sign", "sign-label"}) writer.property(pane.find(part), "margin-top", em(down));
        if (index == 0) writer.property(pause, "font-size", std::to_string(std::max(9.0f, h * 16 / 1080)) + "px");
    }

    void move_dots(double seconds) {
        const float share = ease(seconds, 0.045f);
        for (std::size_t i = 0; i < dots.size(); ++i) {
            const race::Car& car = snapshot.cars[i];
            Dot& dot = dots[i];
            const bool leap = !dot.seen || !car.present || std::hypot(car.x - dot.x, car.z - dot.z) > 60;
            const float part = leap ? 1.0f : share;
            dot.seen = car.present;
            dot.x += (car.x - dot.x) * part;
            dot.z += (car.z - dot.z) * part;
            dot.fx += (car.forward_x - dot.fx) * part;
            dot.fz += (car.forward_z - dot.fz) * part;
        }
        const race::GhostCar& car = snapshot.ghost;
        const float part = ghost.seen && car.present && std::hypot(car.x - ghost.x, car.z - ghost.z) < 60 ? share : 1.0f;
        ghost.seen = car.present;
        ghost.x += (car.x - ghost.x) * part;
        ghost.z += (car.z - ghost.z) * part;
    }

    void order_list(Pane& pane, int focus, int rows) {
        const auto list = rows > 0 ? standings(snapshot, gaps, focus, rows) : std::vector<Standing>{};
        for (std::size_t i = 0; i < pane.rows.size(); ++i) {
            Row& row = pane.rows[i];
            writer.show(row.row, i < list.size());
            if (i >= list.size()) continue;
            const Standing& entry = list[i];
            writer.text(row.place, std::to_string(entry.position));
            writer.text(row.name, entry.name);
            const int status = snapshot.cars[std::size_t(entry.car)].status;
            writer.text(row.gap, entry.finished ? "FINISH" : status == race::OutOfTime ? "OUT" : entry.in_pit ? "PIT" : entry.gap);
            writer.flag(row.row, "focus", entry.focus);
            writer.flag(row.row, "player", entry.player);
            writer.flag(row.row, "gone", status == race::OutOfTime);
        }
    }

    void update_pane(Pane& pane, const RaceHudOptions& options, bool fresh, double seconds) {
        const hud_style style = options.style;
        const race::Player& player = pane.self();
        const bool modern = style == HUD_STYLE_MODERN, any = modern || style == HUD_STYLE_MINIMAL, split = snapshot.players > 1;
        const auto show = [&](const char* name, bool on) { writer.show(pane.find(name), on); return on; };

        writer.flag(pane.root, "spectator", pane.spectator);
        if (pane.spectator) {
            for (const char* name : {"place", "times", "clock", "lamps", "notice", "sign", "sign-label", "radar", "wear", "cluster", "pit", "finish"}) show(name, false);
            show("tower", any);
            show("course", any);
            show("cars", any);
            order_list(pane, snapshot.player[0].car, any ? kRows : 0);
            refresh_map(pane, any);
            return;
        }
        const race::Car& car = snapshot.cars[std::size_t(player.car)];
        if (fresh) pane.delta.update(snapshot, player, car);
        const bool finished = car.status == race::FinishedRace || car.status == race::OutOfTime;
        const bool driving = !finished && !car.in_pit, race_like = snapshot.mode != race::TimeTrial;

        // Position and lap
        if (show("place", any && !finished)) {
            const auto order = race_order(snapshot);
            const int position = int(std::find(order.begin(), order.end(), player.car) - order.begin()) + 1;
            writer.text(pane.find("place-number"), std::to_string(race_like ? position : std::max(0, car.lap)));
            writer.text(pane.find("place-of"), "/" + std::to_string(race_like ? snapshot.cars_present : snapshot.laps));
            writer.text(pane.find("lap-label"), race_like ? "LAP" : "TIME TRIAL");
            writer.text(pane.find("lap"), race_like ? std::to_string(std::clamp(car.lap, 1, std::max(1, snapshot.laps))) + "/" + std::to_string(snapshot.laps) : "");
            writer.flag(pane.root, "two-digits", (race_like ? position : car.lap) >= 10);
        }
        const bool listed = show("tower", modern && race_like && snapshot.cars_present > 1 && !finished && (!split || snapshot.players == 2));
        order_list(pane, player.car, listed ? (split ? kSplitRows : kRows) : 0);

        // Lap times
        if (show("times", modern && snapshot.mode != race::Arcade && !finished)) {
            const bool started = car.lap >= 1 && snapshot.phase >= race::Racing;
            const bool lap_over = player.lap_shown && car.lap >= 2;
            writer.text(pane.find("time-label"), lap_over ? "LAP " + std::to_string(car.lap - 1) : "LAP TIME");
            writer.text(pane.find("lap-time"), !started ? "0:00.00" : format_time(lap_over ? player.last_ticks : player.lap_ticks));
            // Against the ghost when one drives: then the number is what the player sees on the road.
            const bool against_ghost = snapshot.ghost.ticks > 0;
            const auto delta = lap_over ? pane.delta.last_lap_delta() : against_ghost ? snapshot.ghost.gap : pane.delta.delta();
            Rml::Element* chip = pane.find("delta");
            writer.show(chip, delta.has_value());
            if (delta) {
                const std::string words = format_delta(*delta);
                writer.text(chip, words);
                writer.flag(chip, "slower", words[0] == '+');
                writer.flag(chip, "faster", words[0] != '+');
            }
            writer.text(pane.find("last"), format_time(car.lap >= 2 ? player.last_ticks : race::kNoTime));
            writer.text(pane.find("best"), format_time(player.best_ticks));
            writer.flag(pane.find("best"), "improved", lap_over && player.best_ticks >= 0 && player.best_ticks == player.last_ticks);
            writer.text(pane.find("record"), format_time(snapshot.record_ticks));
        }
        if (show("clock", any && snapshot.mode == race::Arcade && !finished)) {
            writer.text(pane.find("clock-value"), std::to_string(std::max(0, snapshot.arcade_seconds)));
            writer.flag(pane.find("clock"), "short", snapshot.arcade_seconds <= 10);
        }

        // Start lamps, notices and signs belong to every style: without them the race has no rules.
        constexpr int kWords = 100, kEach = 50, kEnd = 298;
        const int lamps = snapshot.start_ticks >= kWords && snapshot.start_ticks < kEnd ? (snapshot.start_ticks - kWords) / kEach + 1 : 0;
        if (show("lamps", lamps > 0) && lamps != pane.lamps) pane.canvas("lamps")->redraw();
        pane.lamps = lamps;
        const Notice notice = notice_text(finished ? 0 : player.notice);
        const bool count = lamps > 0;
        if (show("notice", count || notice.words)) {
            constexpr const char* kCount[4] = {"3", "2", "1", "GO"};
            const std::string words = count ? kCount[std::min(lamps, 4) - 1] : notice.words, tone = count ? "count" : notice.tone;
            Rml::Element* element = pane.find("notice");
            for (const char* name : {"bad", "care", "good", "count"}) writer.flag(element, name, tone == name);
            notice_words(element, words);
        }
        const Sign sign = driving ? sign_of(snapshot, player) : Sign{};
        const bool pit_lane = sign.kind == Sign::PitLane;
        const bool changed = sign != pane.sign;
        pane.sign = sign;
        if (show("sign", pit_lane || (any && sign.kind == Sign::Curve)) && changed) pane.canvas("sign")->redraw();
        if (show("sign-label", pit_lane)) writer.text(pane.find("sign-label"), "PIT LANE");

        refresh_map(pane, modern && !finished && !car.in_pit);
        if (show("radar", modern && driving && !split && snapshot.phase >= race::Racing)) pane.canvas("radar")->redraw();

        if (show("wear", (modern || (any && options.tires)) && driving && snapshot.pit_stops)) {
            writer.text(pane.find("fuel-value"), std::to_string(int(std::ceil(player.fuel))) + "%");
            std::uint64_t key = std::uint64_t(player.fuel * 5);
            for (const float tire : player.tire) key = key * 101 + std::uint64_t(tire * 100);
            if (key != pane.still) { pane.canvas("wear-tires")->redraw(); pane.canvas("fuel")->redraw(); }
            pane.still = key;
        }

        // Speed, gear and engine
        const float part = ease(seconds, 0.04f);
        pane.rpm += (float(player.engine_speed) - pane.rpm) * part;
        pane.throttle += (player.throttle - pane.throttle) * part;
        pane.brake += (player.brake - pane.brake) * part;
        pane.blink = blink;
        if (show("cluster", any && driving)) {
            writer.text(pane.find("speed"), std::to_string(shown_speed(std::max(0, car.speed), snapshot.mph)));
            writer.text(pane.find("unit"), snapshot.mph ? "MPH" : "KM/H");
            writer.text(pane.find("gear"), player.gear > 0 ? std::to_string(player.gear) : "N");
            writer.flag(pane.find("gear"), "shift", shift_lights(int(pane.rpm), player.shift_speed).flash);
            const int thousands = std::clamp((player.shift_speed + 1499) / 1000, 6, kNumerals - 1);
            if (thousands != pane.thousands) {
                pane.thousands = thousands;
                for (int i = 0; i < kNumerals; ++i) {
                    const float angle = kDialFrom + kDialSweep * float(i) / float(thousands);
                    Rml::Element* numeral = pane.numerals[std::size_t(i)];
                    writer.show(numeral, i <= thousands);
                    writer.property(numeral, "left", em(9.5f + 6.75f * std::cos(angle)));
                    writer.property(numeral, "top", em(9.5f + 6.75f * std::sin(angle)));
                    writer.flag(numeral, "red", i * 1000 >= player.shift_speed);
                }
            }
            pane.canvas("tach")->redraw();
        }

        if (show("pit", car.in_pit && !finished)) {
            const int stage = player.pit.stage;
            constexpr const char* kTitle[5] = {"PIT STOP", "PIT STOP", "REFUELLING", "TYRE CHANGE", "GO!"};
            writer.text(pane.find("pit-title"), kTitle[std::size_t(stage)]);
            writer.text(pane.find("pit-time"), format_time(player.pit_ticks));
            const auto& prompts = options.pit[std::size_t(pane.player)];
            if (stage == race::Pit::Fuel || stage == race::Pit::Tires) {
                const bool fuel = stage == race::Pit::Fuel;
                const Prompt& prompt = fuel ? prompts.fuel : prompts.tires;
                std::string hint = prompt.parts.empty() ? "" : prompt_html(prompt) + " ";
                hint += fuel ? "Push up. Stay below the red zone" : "Turn round and round";
                writer.rml(pane.find("pit-hint"), hint);
            } else {
                writer.text(pane.find("pit-hint"), "");
            }
            const bool gauge = stage != race::Pit::Enter && stage != race::Pit::Exit;
            if (show("pit-gauge", gauge)) pane.canvas("pit-gauge")->redraw();
        }
        if (show("finish", finished)) {
            const bool out = car.status == race::OutOfTime;
            writer.text(pane.find("finish-title"), out ? "OUT OF THE RACE" : car.place == 1 && race_like ? "WINNER" : "FINISH");
            writer.text(pane.find("finish-place"), out ? "\xE2\x80\x93" : race_like && car.place > 0 ? std::to_string(car.place) + ordinal(car.place) : format_time(player.race_ticks));
            writer.text(pane.find("finish-total"), format_time(out ? race::kNoTime : player.race_ticks));
            writer.text(pane.find("finish-best"), format_time(player.best_ticks));
        }
    }

    // `.notice` has one inline box, so that the colour behind the words fits them.
    void notice_words(Rml::Element* element, const std::string& words) {
        if (!element->GetFirstChild()) {
            auto made = document->CreateElement("span");
            made->SetClass("words", true);
            element->AppendChild(std::move(made));
        }
        writer.text(element->GetFirstChild(), words);
    }

    void refresh_map(Pane& pane, bool on) {
        on = on && snapshot.course;
        writer.show(pane.find("course"), on);
        writer.show(pane.find("cars"), on);
        if (!on) return;
        if (pane.course != snapshot.course->revision) {
            pane.course = snapshot.course->revision;
            pane.canvas("course")->redraw();
        }
        pane.canvas("cars")->redraw();
    }

    void update(const race::Snapshot& next, const RaceHudOptions& options, Rml::Vector2i window, double seconds) {
        const bool fresh = next.update != seen_update;
        seen_update = next.update;
        snapshot = next;
        blink += seconds;
        const bool begun = snapshot.race != race;
        race = snapshot.race;
        if (fresh) gaps.update(snapshot);
        if (begun) for (Dot& dot : dots) dot.seen = false;
        move_dots(seconds);
        for (std::size_t i = 0; i < panes.size(); ++i) {
            Pane& pane = panes[i];
            pane.spectator = snapshot.players == 3 && i == 3;
            const bool used = snapshot.valid && !snapshot.viewing && (int(i) < snapshot.players ? snapshot.player[i].car >= 0 : pane.spectator);
            writer.show(pane.root, used);
            if (!used) continue;
            place(pane, int(i), options, window);
            writer.property(pane.root, "opacity", std::to_string(snapshot.brightness));
            update_pane(pane, options, fresh, seconds);
        }
        const bool paused = snapshot.valid && snapshot.pause.open;
        writer.show(shade, paused);
        writer.show(pause, paused);
        if (!paused) return;
        int shown = 0;
        for (std::size_t i = 0; i < pause_entries.size(); ++i) {
            writer.show(pause_entries[i], snapshot.pause.entry[i]);
            writer.flag(pause_entries[i], "chosen", int(i) == snapshot.pause.cursor);
            shown += snapshot.pause.entry[i];
        }
        writer.property(pause, "margin-top", em(-(3.0f + 3.0f + float(shown) * 2.8f) / 2));
    }
};

RaceHudView::RaceHudView(Rml::ElementDocument* document) : impl_(std::make_unique<Impl>(document)) {}
RaceHudView::~RaceHudView() = default;
void RaceHudView::update(const race::Snapshot& snapshot, const RaceHudOptions& options, Rml::Vector2i window, double seconds) {
    impl_->update(snapshot, options, window, seconds);
}

} // namespace lambo::ui
