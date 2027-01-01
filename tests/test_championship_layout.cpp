// The shipped championship page, laid out by the real RmlUi at the window sizes that players
// use, and driven with the keys that the frontend sends for a keyboard or a controller.
#include <RmlUi/Core.h>

#include <algorithm>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

#include "lambo_championship_view.h"
#include "lambo_config.h"

using namespace lambo;
using championship::Row;
using ui::ChampionshipAction;

namespace {
int failures = 0;
std::string where;
void check(bool condition, const std::string& message) {
    if (!condition && failures++ < 25) std::fprintf(stderr, "FAIL %s: %s\n", where.c_str(), message.c_str());
}
class NoRender : public Rml::RenderInterface {
public:
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex>, Rml::Span<const int>) override { return 1; }
    void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override {}
    void ReleaseGeometry(Rml::CompiledGeometryHandle) override {}
    Rml::TextureHandle LoadTexture(Rml::Vector2i&, const Rml::String&) override { return 0; }
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte>, Rml::Vector2i) override { return 1; }
    void ReleaseTexture(Rml::TextureHandle) override {}
    void EnableScissorRegion(bool) override {}
    void SetScissorRegion(Rml::Rectanglei) override {}
};
struct Box { std::string name; float x, y, w, h; };
Box box_of(Rml::Element* element, const std::string& name) {
    const auto at = element->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
    return {name, at.x, at.y, size.x, size.y};
}
float words_width(Rml::Element* element) { return float(Rml::ElementUtilities::GetStringWidth(element, element->GetInnerRML())); }
}
namespace lambo::config { bool car_select_info() { return false; } }
namespace lambo::quick_race {
int model_of(int category, int paint) { return category * 3 + paint; }
bool car_open(int, unsigned, bool) { return true; }
}

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    NoRender render;
    Rml::SetRenderInterface(&render);
    if (!Rml::Initialise()) return 2;
    for (const char* font : {"LatoLatin-Regular.ttf", "LatoLatin-Bold.ttf", "LatoLatin-BoldItalic.ttf"})
        if (!Rml::LoadFontFace(std::string(argv[2]) + "/" + font)) return 2;
    if (!Rml::LoadFontFace(argv[3])) return 2;
    Rml::Context* context = Rml::CreateContext("championship", {1920, 1080});
    Rml::ElementDocument* document = context->LoadDocument(argv[1]);
    if (!document) return 2;
    {
        ui::ChampionshipView view(document);
        championship::Choices choices{{"Black Forest C", "New Zealand R"}, {"Dry", "Sunset", "Night", "Wet", "Wet night", "Dynamic"}, 0, false, false};
        const ui::QuickRacePrompts prompts{ui::prompt_from_name("Arrow keys"), ui::prompt_from_name("Left Shift"), ui::prompt_from_name("Not set")};
        const auto lay_out = [&](Rml::Vector2i window) {
            context->SetDimensions(window);
            view.update(window, prompts);
            context->Update();
            context->Render();
        };
        const auto key = [&](Rml::Input::KeyIdentifier id) { context->ProcessKeyDown(id, 0); context->Update(); };
        const auto all = [&](const char* selector) { Rml::ElementList list; document->QuerySelectorAll(list, selector); return list; };
        const auto selected = [&] {
            const auto list = all(".place.selected");
            check(list.size() == 1 && list.front()->IsVisible(true), "one visible line is selected");
            return list.empty() ? -1 : list.front()->GetAttribute<int>("data-place", -1);
        };
        const auto value = [&](Row row) { return all(".row .value")[std::size_t(row)]->GetInnerRML(); };
        const auto text = [&](const char* selector) { return document->QuerySelector(selector)->GetInnerRML(); };
        using namespace Rml::Input;

        where = "plan";
        view.open({}, choices, "ADAM");
        document->Show();
        lay_out({1920, 1080});
        check(selected() == 11 && all(".round").size() == 6 && !document->QuerySelector(".table")->IsVisible(), "the page opens on a plan of six rounds");
        for (const auto direction : {KI_DOWN, KI_UP}) {
            std::vector<bool> reached(16);
            for (int i = 0; i < 13; ++i) { reached[std::size_t(selected())] = true; key(direction); }
            check(std::count(reached.begin(), reached.end(), true) == 13 && selected() == 11, "every line can be reached");
        }
        key(KI_RIGHT);
        check(selected() == 12, "BACK is beside START");
        key(KI_RIGHT);
        check(selected() == 11, "and only that");
        key(KI_DOWN);
        key(KI_DOWN);
        key(KI_RIGHT);
        check(value(Row::Rounds) == "7" && all(".round").size() == 7, "one round more");
        while (selected() != int(Row::Round)) key(KI_DOWN);
        key(KI_LEFT);
        check(value(Row::Round) == "7 OF 7" && all(".round").back()->IsClassSet("now"), "the list shows the round that is being changed");
        while (selected() != int(Row::Direction)) key(KI_DOWN);
        key(KI_RIGHT);
        check(all(".round").back()->GetInnerRML().find("MIRRORED") != std::string::npos, "the list follows the plan");
        key(KI_F);
        check(view.take_action() == ChampionshipAction::Begin && view.take_action() == ChampionshipAction::None && view.plan().rounds.size() == 7, "Apply starts it");
        for (const auto id : {KI_ESCAPE, KI_F15}) { key(id); check(view.take_action() == ChampionshipAction::Back, "both back keys leave"); }

        where = "standings";
        championship::Plan plan = view.plan();
        plan.rounds.resize(12, {"wdc-Black Forest C", false, true, 30, "Wet night"});
        plan.cars = 16;
        championship::Season season(plan);
        std::vector<int> order(16);
        std::iota(order.begin(), order.end(), 0);
        std::rotate(order.begin(), order.begin() + 1, order.end());
        check(season.add_result(order), "a result");
        view.open(season, choices, "WWWWWWWWWWWWW");
        lay_out({1920, 1080});
        check(selected() == 13 && !document->QuerySelector(".rows")->IsVisible() && all(".line").size() == 17 && text(".heading") == "AFTER ROUND 1 OF 12", "the standings open after a round");
        check(all(".round .rules")[0]->GetInnerRML() == "16TH" && all(".round")[1]->IsClassSet("now"), "the player's place, and the round to come");
        key(KI_RETURN);
        check(view.take_action() == ChampionshipAction::NextRound, "the next race");
        key(KI_RIGHT);
        check(selected() == 14, "a new championship");
        key(KI_RETURN);
        check(selected() == 11 && document->QuerySelector(".rows")->IsVisible() && view.take_action() == ChampionshipAction::None, "goes to the plan");
        key(KI_ESCAPE);
        check(selected() == 13 && view.take_action() == ChampionshipAction::None, "and back to the standings");
        while (!season.finished()) season.add_result(order);

        for (const bool finished : {false, true})
            for (const bool table : {false, true})
                for (const Rml::Vector2i window : {Rml::Vector2i{640, 480}, {1024, 768}, {1280, 800}, {1920, 1080}, {3440, 1440}, {1080, 1920}}) {
                    where = std::to_string(window.x) + "x" + std::to_string(window.y) + (table ? " standings" : " plan") + (finished ? " at the end" : "");
                    championship::Season shown = season;
                    if (!finished) { shown = championship::Season(plan); shown.add_result(order); }
                    view.open(shown, choices, "WWWWWWWWWWWWW");
                    context->Update();
                    if (!table) { while (selected() != 14) key(KI_RIGHT); key(KI_RETURN); }
                    lay_out(window);
                    std::vector<Box> boxes;
                    for (const char* part : {".heading", ".rows", ".table", ".rounds", ".begin", ".leave", ".next", ".new", ".close", ".hints"})
                        if (Rml::Element* element = document->QuerySelector(part); element->IsVisible()) boxes.push_back(box_of(element, part));
                    check(boxes.size() == (!table ? 6u : finished ? 6u : 7u), "the parts of this page");
                    for (const Box& box : boxes)
                        check(box.w > 1 && box.h > 1 && box.x >= -0.5f && box.y >= -0.5f && box.x + box.w <= float(window.x) + 0.5f && box.y + box.h <= float(window.y) + 0.5f, box.name + " leaves the window");
                    for (std::size_t a = 0; a < boxes.size(); ++a)
                        for (std::size_t b = a + 1; b < boxes.size(); ++b) {
                            const Box &p = boxes[a], &q = boxes[b];
                            check(std::min(p.x + p.w, q.x + q.w) - std::max(p.x, q.x) <= 1 || std::min(p.y + p.h, q.y + q.h) - std::max(p.y, q.y) <= 1, p.name + " covers " + q.name);
                        }
                    for (Rml::Element* word : all(".value, .key, .button, .heading, .driver, .points, .gained, .wins, .course, .rules"))
                        if (word->IsVisible(true))
                            check(words_width(word) <= word->GetBox().GetSize(Rml::BoxArea::Content).x + 0.5f, "\"" + word->GetInnerRML() + "\" does not fit");
                    const auto inside = [&](const char* inner, const char* outer) {
                        const Box last = box_of(all(inner).back(), ""), frame = box_of(document->QuerySelector(outer), "");
                        check(last.y + last.h <= frame.y + frame.h + 0.5f, std::string(inner) + " leaves " + outer);
                    };
                    inside(".round", ".rounds");
                    inside(table ? ".line" : ".row", table ? ".table" : ".rows");
                }
        check(text(".heading").starts_with("CHAMPION") , "the champion");
    }
    Rml::Shutdown();
    std::printf(failures ? "%d failures\n" : "PASS championship layout\n", failures);
    return failures != 0;
}
