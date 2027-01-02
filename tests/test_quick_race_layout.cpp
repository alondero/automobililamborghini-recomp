// The shipped quick race page, laid out by the real RmlUi at the window sizes that players
// use, and driven with the keys that the frontend sends for a keyboard or a controller.
#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "lambo_canvas.h"
#include "lambo_config.h"
#include "lambo_quick_race_view.h"

using namespace lambo;
using quick_race::Row;

namespace {
constexpr const char* kWeather[]{"Dry", "Sunset", "Night", "Wet", "Wet night", "Dynamic"};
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
namespace lambo::config {
int choice(Choice) { return 0; }
void set_choice(Choice, int) {}
std::span<const char* const> choice_names(Choice) { return kWeather; }
int race_cars() { return 6; }
void set_race_cars(int) {}
bool car_select_info() { return false; }
}
namespace lambo::cheats { enum class Cheat; bool enabled(Cheat) { return false; } }
namespace lambo::championship { void race_launched(bool) {} }
namespace lambo::wdc { std::vector<std::string> course_titles() { return {}; } }
extern "C" void lambo_warp_race(const int*, int) {}

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    NoRender render;
    Rml::SetRenderInterface(&render);
    if (!Rml::Initialise()) return 2;
    for (const char* font : {"LatoLatin-Regular.ttf", "LatoLatin-Bold.ttf", "LatoLatin-BoldItalic.ttf"})
        if (!Rml::LoadFontFace(std::string(argv[2]) + "/" + font)) return 2;
    if (!Rml::LoadFontFace(argv[3])) return 2;
    ui::Canvas::register_element();
    Rml::Context* context = Rml::CreateContext("quick-race", {1920, 1080});
    Rml::ElementDocument* document = context->LoadDocument(argv[1]);
    if (!document) return 2;
    {
        ui::QuickRaceView view(document);
        quick_race::Limits limits;
        limits.courses = {"Black Forest C", "New Zealand"};
        view.open(limits);
        document->Show();
        const auto prompts_for = [](int variant) {
            ui::QuickRacePrompts p;
            if (variant == 0) {
                p.choose = ui::Prompt{{{"\xC2\xA4", true, "Arrow keys"}}};
                p.start = ui::Prompt{{{"F", true, "F"}}};
                p.back = ui::Prompt{{{"", false, "Escape"}}};
            } else if (variant == 1) {
                p.choose = ui::prompt_from_name("Arrow keys");
                p.start = ui::prompt_from_name("Not set");
                p.back = ui::prompt_from_name("Left Shift");
            } else {
                p.choose = ui::Prompt{{{"\xE2\x86\x91", true, "Up"}, {"\xE2\x86\x93", true, "Down"},
                                       {"\xE2\x86\x90", true, "Left"}, {"\xE2\x86\x92", true, "Right"}}};
                p.start = ui::prompt_from_name("Left Shift");
                p.back = ui::prompt_from_name("Not set");
            }
            return p;
        };
        const auto lay_out = [&](Rml::Vector2i window, const ui::QuickRacePrompts& prompts) {
            context->SetDimensions(window);
            view.update(window, prompts);
            context->Update();
            context->Render();
        };
        const auto key = [&](Rml::Input::KeyIdentifier id) { context->ProcessKeyDown(id, 0); context->Update(); };
        const auto places = [&] { Rml::ElementList all; document->QuerySelectorAll(all, ".place"); return all; };
        const auto selected = [&] {
            int at = -1, count = 0;
            for (Rml::Element* place : places()) if (place->IsClassSet("selected")) { at = place->GetAttribute<int>("data-place", -1); ++count; }
            check(count == 1, "one line is selected");
            return at;
        };
        const auto value = [&](Row row) { Rml::ElementList all; document->QuerySelectorAll(all, ".row .value"); return all[std::size_t(row)]->GetInnerRML(); };
        using namespace Rml::Input;

        where = "keys";
        lay_out({1920, 1080}, prompts_for(0));
        check(places().size() == quick_race::kRows + 2, "all the lines are there");
        check(selected() == 10, "the page opens on START RACE");
        key(KI_RETURN);
        check(view.take_action() == ui::QuickRaceAction::Start && view.take_action() == ui::QuickRaceAction::None, "one press starts the race");
        key(KI_RIGHT);
        check(selected() == 11, "BACK is beside START RACE");
        key(KI_RETURN);
        check(view.take_action() == ui::QuickRaceAction::Back, "BACK");
        for (const auto id : {KI_RIGHT, KI_LEFT}) {
            key(id);
            check(selected() == 10, "left and right go between the two buttons");
            key(id);
            check(selected() == 11, "and back again");
        }
        // Down and up reach every line once, and come round.
        for (const auto direction : {KI_DOWN, KI_UP}) {
            const int from = selected();
            std::vector<bool> reached(12);
            for (int i = 0; i < 12; ++i) { reached[std::size_t(selected())] = true; key(direction); }
            check(std::count(reached.begin(), reached.end(), true) == 12 && selected() == from, "every line can be reached");
        }
        key(KI_DOWN);
        check(selected() == int(Row::Mode), "the first line follows the last");
        key(KI_RIGHT);
        check(value(Row::Mode) == "TIME TRIAL", "right changes a line");
        std::vector<int> walked;
        for (int i = 0; i < 9; ++i) { walked.push_back(selected()); key(KI_DOWN); }
        check(walked == std::vector<int>{0, 1, 2, 4, 6, 7, 8, 9, 10}, "lines that a time trial does not use are passed over");
        while (selected() != 0) key(KI_UP);
        key(KI_LEFT);
        check(value(Row::Mode) == "SINGLE RACE", "left goes back");
        key(KI_DOWN);
        key(KI_RETURN);
        check(value(Row::Circuit) == "CIRCUIT 2", "Enter also changes a line");
        for (const auto id : {KI_ESCAPE, KI_F15}) { key(id); check(view.take_action() == ui::QuickRaceAction::Back, "both back keys leave"); }
        key(KI_F);
        check(view.take_action() == ui::QuickRaceAction::Start, "Apply starts from any line");
        check(view.request().launch[LAUNCH_CIRCUIT] == 1, "the request has the choice");

        where = "mouse";
        const auto click = [&](Rml::Element* element) {
            const Box box = box_of(element, "");
            context->ProcessMouseMove(int(box.x + box.w / 2), int(box.y + box.h / 2), 0);
            context->ProcessMouseButtonDown(0, 0);
            context->ProcessMouseButtonUp(0, 0);
            context->Update();
        };
        Rml::ElementList less, more;
        document->QuerySelectorAll(less, ".less");
        document->QuerySelectorAll(more, ".more");
        click(more[std::size_t(Row::Laps)]);
        check(value(Row::Laps) == "4" && selected() == int(Row::Laps), "a click on > steps forward");
        click(less[std::size_t(Row::Laps)]);
        click(less[std::size_t(Row::Laps)]);
        check(value(Row::Laps) == "2", "a click on < steps back");
        click(document->QuerySelector(".start"));
        check(view.take_action() == ui::QuickRaceAction::Start, "a click starts the race");
        // The page moves under a pointer that lies still, as when it opens.
        key(KI_UP);
        const int chosen = selected();
        for (const Rml::Vector2i window : {Rml::Vector2i{1280, 720}, {3440, 1440}, {1920, 1080}}) lay_out(window, prompts_for(0));
        document->Hide();
        context->Update();
        document->Show();
        context->Update();
        check(selected() == chosen, "a mouse that lies still must not move the selection");
        view.update({1920, 1080}, prompts_for(0));
        context->Update();
        check(document->QuerySelector(".hints")->IsVisible(), "a controller sees its own hints");
        for (int variant = 0; variant < 3; ++variant) {
            where = "hint layout " + std::to_string(variant);
            for (const Rml::Vector2i window : {Rml::Vector2i{640, 480}, {1024, 768}, {1280, 800}, {1920, 1080}, {3440, 1440}, {5120, 1440}}) {
                lay_out(window, prompts_for(variant));
                const Box hints = box_of(document->QuerySelector(".hints"), "hints");
                check(hints.w > 1 && hints.h > 1 && hints.x >= -0.5f && hints.x + hints.w <= float(window.x) + 0.5f &&
                      hints.y + hints.h <= float(window.y) + 0.5f, "the hints stay inside the window");
                Rml::ElementList all;
                document->QuerySelectorAll(all, ".hint");
                check(all.size() == 3, "all three hints are there");
                for (Rml::Element* hint : all) {
                    const Box box = box_of(hint, "hint");
                    check(box.h <= hints.h + 0.5f, "a hint breaks onto two lines");
                    check(box.y >= hints.y - 0.5f && box.y + box.h <= hints.y + hints.h + 0.5f, "a hint leaves the row");
                    Rml::ElementList keys;
                    hint->QuerySelectorAll(keys, ".prompt-glyph, .prompt-name");
                    check(!keys.empty(), "a hint has a key");
                }
            }
        }

        // Every car, every circuit and the longest words, at every size.
        for (const Rml::Vector2i window : {Rml::Vector2i{640, 480}, {1024, 768}, {1280, 800}, {1920, 1080}, {3440, 1440}, {5120, 1440}, {1080, 1920}})
            for (int step = 0; step < 8; ++step) {
                where = std::to_string(window.x) + "x" + std::to_string(window.y) + " step " + std::to_string(step);
                while (selected() != int(Row::Circuit)) key(KI_UP);
                key(KI_RIGHT);
                while (selected() != int(Row::Car)) key(KI_DOWN);
                key(KI_RIGHT);
                lay_out(window, prompts_for(0));
                std::vector<Box> boxes;
                for (const char* part : {"heading", "rows", "card", "start", "back", "hints"}) boxes.push_back(box_of(document->QuerySelector(std::string(".") + part), part));
                for (const Box& box : boxes)
                    check(box.w > 1 && box.h > 1 && box.x >= -0.5f && box.y >= -0.5f && box.x + box.w <= float(window.x) + 0.5f && box.y + box.h <= float(window.y) + 0.5f, box.name + " leaves the window");
                for (std::size_t a = 0; a < boxes.size(); ++a)
                    for (std::size_t b = a + 1; b < boxes.size(); ++b) {
                        const Box &p = boxes[a], &q = boxes[b];
                        check(std::min(p.x + p.w, q.x + q.w) - std::max(p.x, q.x) <= 1 || std::min(p.y + p.h, q.y + q.h) - std::max(p.y, q.y) <= 1, p.name + " covers " + q.name);
                    }
                Rml::ElementList words;
                document->QuerySelectorAll(words, ".value, .key, .figure, .label, .model, .maker, .button, .heading");
                check(words.size() == 33, "all the words are there");
                for (Rml::Element* word : words)
                    check(words_width(word) <= word->GetBox().GetSize(Rml::BoxArea::Content).x + 0.5f, "\"" + word->GetInnerRML() + "\" does not fit");
                Rml::ElementList rows, badges;
                document->QuerySelectorAll(rows, ".row");
                check(box_of(rows.back(), "").y + box_of(rows.back(), "").h <= boxes[1].y + boxes[1].h + 0.5f, "the lines fit in the list");
                document->QuerySelectorAll(badges, ".badge");
                Rml::ElementList stats;
                document->QuerySelectorAll(stats, ".stat");
                check(box_of(badges.back(), "").y + box_of(badges.back(), "").h <= box_of(stats.front(), "").y, "the badges stay above the figures");
                check(box_of(stats.back(), "").y + box_of(stats.back(), "").h <= boxes[2].y + boxes[2].h, "the figures stay in the card");
            }
    }
    Rml::Shutdown();
    std::printf(failures ? "%d failures\n" : "PASS quick race layout\n", failures);
    return failures != 0;
}
