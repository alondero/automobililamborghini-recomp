// The shipped race display, laid out by the real RmlUi at the window sizes that players
// use. Geometry is counted, not drawn: this is a test of the layout and of what is on
// screen in which part of a race.
#include <RmlUi/Core.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "lambo_canvas.h"
#include "lambo_mirror.h"
#include "lambo_race_hud_view.h"
#include "../guest/race_words.h"

using namespace lambo;

namespace lambo::config { bool car_select_info() { return false; } } // linked with the car names

namespace {
int failures = 0;
std::string where;
void check(bool condition, const std::string& message) {
    if (condition) return;
    if (failures++ < 25) std::fprintf(stderr, "FAIL %s: %s\n", where.c_str(), message.c_str());
}

class CountingRender : public Rml::RenderInterface {
public:
    int vertices = 0;
    bool finite = true;
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> made, Rml::Span<const int> indices) override {
        vertices += int(made.size());
        for (const auto& v : made) finite = finite && std::isfinite(v.position.x) && std::isfinite(v.position.y);
        for (const int i : indices) finite = finite && i >= 0 && i < int(made.size());
        return 1;
    }
    void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override {}
    void ReleaseGeometry(Rml::CompiledGeometryHandle) override {}
    Rml::TextureHandle LoadTexture(Rml::Vector2i&, const Rml::String&) override { return 0; }
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte>, Rml::Vector2i) override { return 1; }
    void ReleaseTexture(Rml::TextureHandle) override {}
    void EnableScissorRegion(bool) override {}
    void SetScissorRegion(Rml::Rectanglei) override {}
};

struct Box { std::string name; float x, y, w, h; };

bool visible(Rml::Element* element) {
    for (; element; element = element->GetParentNode())
        if (element->GetProperty<Rml::Style::Display>("display") == Rml::Style::Display::None) return false;
    return true;
}
Box box_of(Rml::Element* element, const std::string& name) {
    const auto at = element->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
    return {name, at.x, at.y, size.x, size.y};
}

race::Snapshot full_race(int players, int cars) {
    race::Snapshot s;
    s.valid = true;
    s.race = 1;
    s.update = 1;
    s.players = players;
    s.field = s.cars_present = cars;
    s.laps = 10;
    s.pit_stops = true;
    s.record_ticks = 5000;
    auto course = std::make_shared<race::Course>();
    course->revision = 7;
    for (int i = 0; i < 120; ++i) {
        const float a = float(i) * 0.05236f;
        course->line.push_back({std::cos(a) * 900, std::sin(a) * 300 + std::sin(a * 3) * 80});
    }
    course->low = {-900, -380};
    course->high = {900, 380};
    course->finish = course->line[0];
    s.course = course;
    for (int i = 0; i < cars; ++i)
        s.cars[size_t(i)] = {.present = true, .channel = i < players ? i + 1 : i - players + 5, .rank = cars - i, .lap = 9,
                             .category = i % 8, .speed = 288, .progress = 800.0f + float(i), .x = 900.0f + float(i) * 3, .z = float(i)};
    for (int i = 0; i < players; ++i) {
        auto& p = s.player[size_t(i)];
        p.car = i;
        p.name = "WWWWWWWWWWWW"; // the longest
        p.engine_speed = 6900;
        p.shift_speed = 7000;
        p.gear = 5;
        p.throttle = 1;
        p.fuel = 100;
        p.lap_ticks = 35999;
        p.last_ticks = 35998;
        p.best_ticks = 35997;
        p.notice = NOTICE_ALMOST_EMPTY;
        p.pit_sign = 1;
    }
    return s;
}

const char* const kParts[] = {"place", "tower", "times", "clock", "lamps", "notice .words", "sign", "sign-label",
                              "course", "radar", "wear", "cluster", "pit", "finish"};

struct Harness {
    Rml::Context* context;
    Rml::ElementDocument* document;
    ui::RaceHudView view;
    CountingRender& render;
    std::uint64_t update = 10;

    std::vector<Box> layout(race::Snapshot s, ui::RaceHudOptions options, Rml::Vector2i window) {
        context->SetDimensions(window);
        std::vector<Box> boxes;
        for (int i = 0; i < 2; ++i) { // the second one has something to compare with
            s.update = ++update;
            view.update(s, options, window, 1 / 60.0);
            context->Update();
            context->Render();
        }
        Rml::ElementList panes;
        document->QuerySelectorAll(panes, ".pane");
        for (size_t p = 0; p < panes.size(); ++p)
            for (const char* part : kParts)
                if (Rml::Element* element = panes[p]->QuerySelector(std::string(".") + part); element && visible(element))
                    boxes.push_back(box_of(element, std::string(part) + " " + std::to_string(p + 1)));
        if (Rml::Element* pause = document->QuerySelector(".pause"); visible(pause)) boxes.push_back(box_of(pause, "pause"));
        return boxes;
    }
};

bool has(const std::vector<Box>& boxes, const std::string& name) {
    for (const Box& box : boxes) if (box.name == name) return true;
    return false;
}

void check_boxes(const std::vector<Box>& boxes, Rml::Vector2i window) {
    for (const Box& box : boxes) {
        check(box.w > 1 && box.h > 1, box.name + " is empty");
        check(box.x >= 0 && box.y >= 0 && box.x + box.w <= float(window.x) + 0.5f && box.y + box.h <= float(window.y) + 0.5f, box.name + " leaves the window");
    }
    for (size_t a = 0; a < boxes.size(); ++a)
        for (size_t b = a + 1; b < boxes.size(); ++b) {
            const Box &p = boxes[a], &q = boxes[b];
            const float w = std::min(p.x + p.w, q.x + q.w) - std::max(p.x, q.x), h = std::min(p.y + p.h, q.y + q.h) - std::max(p.y, q.y);
            check(w <= 1 || h <= 1, p.name + " covers " + q.name);
        }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    CountingRender render;
    Rml::SetRenderInterface(&render);
    if (!Rml::Initialise()) return 2;
    for (const char* font : {"LatoLatin-Regular.ttf", "LatoLatin-Bold.ttf", "LatoLatin-BoldItalic.ttf"})
        if (!Rml::LoadFontFace(std::string(argv[2]) + "/" + font)) return 2;
    if (!Rml::LoadFontFace(argv[3])) return 2;
    ui::Canvas::register_element();
    Rml::Context* context = Rml::CreateContext("race-hud", {1920, 1080});
    Rml::ElementDocument* document = context->LoadDocument(argv[1]);
    if (!document) return 2;
    document->Show();
    {
        Harness h{context, document, ui::RaceHudView(document), render};
        const Rml::Vector2i sizes[] = {{640, 480}, {1280, 720}, {1280, 800}, {1920, 1080}, {3440, 1440}, {5120, 1440}, {3840, 2160}};
        for (const auto window : sizes) {
            const std::string size = std::to_string(window.x) + "x" + std::to_string(window.y);
            for (const int players : {1, 2, 3, 4}) for (const bool side : {false, true}) {
                if (side && players != 2) continue;
                where = size + " with " + std::to_string(players) + " players" + (side ? " side by side" : "");
                race::Snapshot s = full_race(players, 16);
                s.side_by_side = side;
                auto boxes = h.layout(s, {}, window);
                check_boxes(boxes, window);
                for (int p = 1; p <= players; ++p)
                    for (const char* part : {"place", "times", "cluster", "course", "wear", "notice .words", "sign"})
                        check(has(boxes, std::string(part) + " " + std::to_string(p)), std::string(part) + " is missing");
                check(has(boxes, "radar 1") == (players == 1), "the radar is for one player");
                check(has(boxes, "tower 4") == (players == 3), "the free view of three players shows the order");

                where += ", start";
                s.start_ticks = 160;
                for (auto& p : s.player) p.notice = p.pit_sign = 0;
                boxes = h.layout(s, {}, window);
                check_boxes(boxes, window);
                check(has(boxes, "lamps 1") && has(boxes, "notice .words 1"), "the countdown must show");

                where += ", pit and finish";
                s.start_ticks = 298;
                s.cars[0].in_pit = true;
                s.player[0].pit.stage = race::Pit::Tires;
                if (players > 1) s.cars[1].status = race::FinishedRace, s.cars[1].place = 12;
                boxes = h.layout(s, {}, window);
                check_boxes(boxes, window);
                check(has(boxes, "pit 1") && !has(boxes, "cluster 1"), "the pits replace the speed");
                check(players == 1 || (has(boxes, "finish 2") && !has(boxes, "cluster 2")), "the finish replaces the race");
            }
            where = size + " arcade";
            race::Snapshot arcade = full_race(1, 6);
            arcade.mode = race::Arcade;
            arcade.arcade_seconds = 999;
            const auto boxes = h.layout(arcade, {}, window);
            check_boxes(boxes, window);
            check(has(boxes, "clock 1") && !has(boxes, "times 1"), "arcade races have a clock");

            // The rear-view mirror is part of the game's picture, below this display.
            const mirror::Glass glass = mirror::place(false, false);
            const float unit = float(window.y) / 240, edge = 2.6f * unit;
            const Box mirror_box{"mirror", float(window.x) / 2 - glass.width * unit / 2 - edge, glass.top * unit - edge,
                                 glass.width * unit + edge * 2, glass.height * unit + edge * 2};
            const ui::RaceHudOptions with_mirror{.mirror_bottom = mirror::bottom_share(glass)};
            const auto check_mirror = [&](const race::Snapshot& shown, const char* what) {
                where = size + " with the mirror, " + what;
                auto parts = h.layout(shown, with_mirror, window);
                parts.push_back(mirror_box);
                check_boxes(parts, window);
                return parts;
            };
            check_mirror(arcade, "arcade");
            race::Snapshot mirrored = full_race(1, 16);
            check(has(check_mirror(mirrored, "race"), "sign 1"), "the pit sign must show");
            mirrored.start_ticks = 160;
            mirrored.player[0].notice = mirrored.player[0].pit_sign = 0;
            check(has(check_mirror(mirrored, "start"), "lamps 1"), "the countdown must show");
        }
        check(render.vertices > 1000 && render.finite, "the canvases must draw valid shapes");

        const Rml::Vector2i window{1920, 1080};
        where = "styles";
        race::Snapshot s = full_race(1, 16);
        auto boxes = h.layout(s, {.style = HUD_STYLE_MINIMAL}, window);
        check(has(boxes, "cluster 1") && has(boxes, "place 1") && has(boxes, "notice .words 1") && !has(boxes, "tower 1") &&
              !has(boxes, "course 1") && !has(boxes, "times 1") && !has(boxes, "radar 1"), "Minimal is speed, place and notices");
        boxes = h.layout(s, {.style = HUD_STYLE_HIDDEN}, window);
        for (const Box& box : boxes) check(box.name == "notice .words 1" || box.name.starts_with("sign"), box.name + " must hide");
        check(has(boxes, "sign 1") && has(boxes, "sign-label 1"), "every style shows the way into the pits");
        // Curves are advice: the plain picture of Hidden goes without them.
        s.player[0].pit_sign = 0;
        for (int turn = 1; turn <= race::kTurnSigns; ++turn) {
            s.player[0].turn_sign = turn;
            boxes = h.layout(s, {.style = HUD_STYLE_MINIMAL}, window);
            check(has(boxes, "sign 1") && !has(boxes, "sign-label 1"), "a curve is no pit lane");
            check(!has(h.layout(s, {.style = HUD_STYLE_HIDDEN}, window), "sign 1"), "Hidden has no curves");
        }
        s.player[0].turn_sign = 0;
        s.player[0].pit_sign = 1;
        // The game's own setting for the tyres.
        check(!has(h.layout(s, {.style = HUD_STYLE_MINIMAL}, window), "wear 1"), "Minimal has no tyres of its own");
        check(!has(h.layout(s, {.style = HUD_STYLE_HIDDEN, .tires = true}, window), "wear 1"), "Hidden stays hidden");
        for (const int players : {1, 2, 3, 4}) {
            const race::Snapshot field = full_race(players, 16);
            boxes = h.layout(field, {.style = HUD_STYLE_MINIMAL, .tires = true}, window);
            check_boxes(boxes, window);
            check(has(boxes, "wear 1"), "Tyre Display adds them to Minimal");
        }
        race::Snapshot endless = s;
        endless.pit_stops = false;
        check(!has(h.layout(endless, {.style = HUD_STYLE_MINIMAL, .tires = true}, window), "wear 1"), "tyres last where there are no pits");
        for (const auto style : {HUD_STYLE_MODERN, HUD_STYLE_MINIMAL, HUD_STYLE_HIDDEN}) {
            race::Snapshot held = s;
            held.pause.open = true;
            held.pause.entry = {true, true, true, true, false, false, true};
            held.pause.cursor = 3;
            boxes = h.layout(held, {.style = style}, window);
            check(has(boxes, "pause"), "every style needs the pause menu");
            Rml::ElementList entries, chosen;
            document->QuerySelectorAll(entries, ".pause-entry");
            int shown = 0;
            for (auto* entry : entries) shown += visible(entry);
            document->QuerySelectorAll(chosen, ".pause-entry.chosen");
            check(shown == 5 && chosen.size() == 1 && visible(chosen[0]), "the pause menu must follow the game's cursor");
            const Box& pause = boxes.back();
            check(std::fabs(pause.y + pause.h / 2 - 540) < 25, "the pause menu belongs in the middle");
        }
        where = "outside a race";
        check(h.layout({}, {}, window).empty(), "menus and the demo must stay clear");
        s.viewing = true;
        check(h.layout(s, {}, window).empty(), "the look at the cars must stay clear");
        s.viewing = false;
        where = "original aspect";
        for (const Box& box : h.layout(s, {.picture_aspect = 4.0f / 3.0f}, window))
            check(box.x >= 239 && box.x + box.w <= 1681, box.name + " must stay on the picture");
        where = "pit prompts";
        for (int variant = 0; variant < 3; ++variant) {
            ui::RaceHudOptions options;
            for (int p = 0; p < race::kPlayers; ++p) {
                if (variant == 0) {
                    options.pit[size_t(p)].fuel = ui::Prompt{{{"\xE2\x87\xA7", true, "Left stick up"}}};
                    options.pit[size_t(p)].tires = ui::Prompt{{{"\xE2\x87\xB2", true, "Left stick"}}};
                } else if (variant == 1) {
                    options.pit[size_t(p)].fuel = ui::prompt_from_name("Left Shift");
                    options.pit[size_t(p)].tires = ui::prompt_from_name("Not set");
                } else {
                    options.pit[size_t(p)].fuel = ui::Prompt{{{"\xE2\x86\x91", true, "Up"}, {"\xE2\x86\x93", true, "Down"},
                                                             {"\xE2\x86\x90", true, "Left"}, {"\xE2\x86\x92", true, "Right"}}};
                    options.pit[size_t(p)].tires = ui::prompt_from_name("Left Shift");
                }
            }
            for (const Rml::Vector2i size : {Rml::Vector2i{640, 480}, {1280, 720}, {1920, 1080}, {5120, 1440}}) {
                for (const int stage : {race::Pit::Fuel, race::Pit::Tires}) {
                    where = "pit prompts " + std::to_string(variant) + " " + std::to_string(size.x) + "x" +
                            std::to_string(size.y) + " stage " + std::to_string(stage);
                    race::Snapshot pit = full_race(1, 16);
                    pit.cars[0].in_pit = true;
                    pit.player[0].pit.stage = stage;
                    auto boxes = h.layout(pit, options, size);
                    check_boxes(boxes, size);
                    Rml::Element* hint = document->QuerySelector(".pane .pit-hint");
                    const Box box = box_of(hint, "pit hint");
                    Rml::ElementList keys;
                    hint->QuerySelectorAll(keys, ".prompt-glyph, .prompt-name");
                    check(!keys.empty(), "the pit hint has its prompt");
                    check(box.x >= 0 && box.x + box.w <= float(size.x) + 0.5f && box.h > 1, "the pit hint leaves its pane");
                    Rml::ElementList all;
                    document->QuerySelectorAll(all, ".prompt-glyph, .prompt-name");
                    for (Rml::Element* key : all) {
                        const Box key_box = box_of(key, "prompt");
                        check(std::fabs(key_box.y - box.y) < box.h + 1, "a prompt breaks onto a second line");
                    }
                }
            }
        }
        where = "broken input";
        h.layout(s, {}, window);
        s.player[0].car = -1;
        check(h.layout(s, {}, window).empty(), "a player without a car has no display");
        s = full_race(1, 16);
        s.player[0].shift_speed = -5;
        s.player[0].engine_speed = 32767;
        s.cars[0].lap = 32767;
        s.course = nullptr;
        h.layout(s, {}, window);
        check(render.finite, "shapes must stay valid");
    }
    Rml::Shutdown();
    Rml::SetRenderInterface(nullptr);
    if (!failures) std::puts("Race display layout: all checks passed");
    return failures ? 1 : 0;
}
