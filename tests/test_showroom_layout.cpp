// The shipped showroom document, laid out by the real RmlUi at the window sizes that
// players use, for all eight cars. Nothing is drawn.
#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "lambo_canvas.h"
#include "lambo_car_card.h"
#include "lambo_showroom_view.h"

using namespace lambo;
namespace lambo::config { bool car_select_info() { return false; } } // linked with the car names

namespace {
int failures = 0;
std::string where;
void check(bool condition, const std::string& message) {
    if (condition) return;
    if (failures++ < 25) std::fprintf(stderr, "FAIL %s: %s\n", where.c_str(), message.c_str());
}

class NoRender : public Rml::RenderInterface {
public:
    int vertices = 0;
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> made, Rml::Span<const int>) override { vertices += int(made.size()); return 1; }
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
// The space that the letters of an element take, without its box.
float words_width(Rml::Element* element) { return float(Rml::ElementUtilities::GetStringWidth(element, element->GetInnerRML())); }

showroom::Snapshot screen(int category, int selected) {
    using showroom::Item;
    showroom::Snapshot s;
    s.valid = true;
    s.category = category;
    s.shown = 1;
    s.engine_offered = true;
    s.items = {{Item::Previous, "", false, true}, {Item::Button, "SELECT", false, true}, {Item::Next, "", false, true},
               {Item::Button, "GEAR BOX", false, true}, {Item::Value, "AUTOMATIC", false, true}};
    s.items[std::size_t(selected)].selected = true;
    return s;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    NoRender render;
    Rml::SetRenderInterface(&render);
    if (!Rml::Initialise()) return 2;
    for (const char* font : {"LatoLatin-Regular.ttf", "LatoLatin-Bold.ttf", "LatoLatin-BoldItalic.ttf"})
        if (!Rml::LoadFontFace(std::string(argv[2]) + "/" + font)) return 2;
    if (!Rml::LoadFontFace(argv[3])) return 2;
    ui::Canvas::register_element();
    Rml::Context* context = Rml::CreateContext("showroom", {1920, 1080});
    Rml::ElementDocument* document = context->LoadDocument(argv[1]);
    if (!document) return 2;
    document->Show();
    {
        ui::ShowroomView view(document);
        const auto prompts_for = [](int variant) {
            ui::ShowroomPrompts p;
            if (variant == 0) { // keyboard glyphs
                p.look = ui::Prompt{{{"\xC2\xA4", true, "Arrow keys"}}};
                p.close_up = ui::Prompt{{{"Q", true, "Q"}}};
                p.rev = ui::Prompt{{{"R", true, "R"}}};
                p.back = ui::Prompt{{{"", false, "Left Shift"}}};
            } else if (variant == 1) { // longest plain names
                p.look = ui::prompt_from_name("Arrow keys");
                p.close_up = ui::prompt_from_name("Not set");
                p.rev = ui::prompt_from_name("R");
                p.back = ui::prompt_from_name("Left Shift");
            } else { // four separate glyphs
                p.look = ui::Prompt{{{"\xE2\x86\x91", true, "Up"}, {"\xE2\x86\x93", true, "Down"},
                                     {"\xE2\x86\x90", true, "Left"}, {"\xE2\x86\x92", true, "Right"}}};
                p.close_up = ui::prompt_from_name("Left Shift");
                p.rev = ui::prompt_from_name("Not set");
                p.back = ui::Prompt{{{"\xE2\x87\xA3", true, "Triangle"}}};
            }
            return p;
        };
        const auto lay_out = [&](const showroom::Snapshot& s, const ui::ShowroomPrompts& prompts,
                                 float aspect, Rml::Vector2i window) {
            context->SetDimensions(window);
            for (int i = 0; i < 90; ++i) view.update(s, prompts, aspect, window, 1 / 60.0);
            context->Update();
            context->Render();
        };
        for (const Rml::Vector2i window : {Rml::Vector2i{640, 480}, {1280, 800}, {1920, 1080}, {3440, 1440}, {5120, 1440}})
            for (const float aspect : {0.0f, 4.0f / 3.0f})
                for (int variant = 0; variant < 3; ++variant)
                for (int category = 0; category < 8; ++category) {
                    where = std::to_string(window.x) + "x" + std::to_string(window.y) + " car " + std::to_string(category);
                    showroom::Snapshot s = screen(category, 1);
                    s.rpm = 6000;
                    s.redline = 7000;
                    lay_out(s, prompts_for(variant), aspect, window);
                    std::vector<Box> boxes;
                    for (const char* part : {"heading", "card", "engine", "controls", "hints"}) boxes.push_back(box_of(document->QuerySelector(std::string(".") + part), part));
                    for (const Box& box : boxes)
                        check(box.w > 1 && box.h > 1 && box.x >= -0.5f && box.y >= -0.5f && box.x + box.w <= float(window.x) + 0.5f && box.y + box.h <= float(window.y) + 0.5f, box.name + " leaves the window");
                    for (std::size_t a = 0; a < boxes.size(); ++a)
                        for (std::size_t b = a + 1; b < boxes.size(); ++b) {
                            const Box &p = boxes[a], &q = boxes[b];
                            check(std::min(p.x + p.w, q.x + q.w) - std::max(p.x, q.x) <= 1 || std::min(p.y + p.h, q.y + q.h) - std::max(p.y, q.y) <= 1, p.name + " covers " + q.name);
                        }
                    // The longest names stay beside the card, and the row of buttons in one line.
                    Rml::Element* model = document->QuerySelector(".model");
                    check(box_of(model, "").x + words_width(model) < boxes[1].x, "the name runs into the card");
                    Rml::ElementList buttons, hints, badges;
                    document->QuerySelectorAll(buttons, ".button");
                    document->QuerySelectorAll(hints, ".hint");
                    document->QuerySelectorAll(badges, ".badge");
                    check(buttons.size() == 4 && hints.size() == 4 && badges.size() == 3, "all parts are there");
                    for (const Rml::ElementList* line : {&buttons, &hints, &badges}) for (Rml::Element* e : *line) {
                        const Box box = box_of(e, "");
                        check(std::abs(box.y - box_of(line->front(), "").y) < 1.5f, "a row breaks into two lines");
                        check(box.x >= 0 && box.x + box.w <= float(window.x), "a row leaves the window");
                    }
                    Rml::ElementList does, pads;
                    document->QuerySelectorAll(does, ".hint .does");
                    document->QuerySelectorAll(pads, ".hint .pad");
                    check(does.size() == 4 && pads.size() == 4, "every hint has a button and words");
                    for (std::size_t i = 0; i < std::min(does.size(), pads.size()); ++i) {
                        const Box word = box_of(does[i], ""), pad = box_of(pads[i], "");
                        check(std::abs(word.y - box_of(does[0], "").y) < 1.5f, "the words of the hints share a line");
                        check(std::abs(word.y + word.h / 2 - pad.y - pad.h / 2) < 0.2f * word.h, "a button sits level with its words");
                    }
                    Rml::Element* bars = document->QuerySelector(".engine .revs");
                    Rml::Element* rpm = document->QuerySelector(".engine .rpm");
                    check(bars && rpm && box_of(bars, "").x + box_of(bars, "").w <= box_of(rpm, "").x + box_of(rpm, "").w - words_width(rpm), "the rev counter runs under its number");
                    if (const float wide = float(window.y) * 16 / 9; float(window.x) > wide)
                        check(boxes[0].x > (float(window.x) - wide) / 2 - 1, "the texts stay together in a wide window");
                }
        where = "content";
        const Rml::Vector2i window{1920, 1080};
        for (int selected : {0, 1, 2, 3}) {
            lay_out(screen(0, selected), prompts_for(0), 0, window);
            Rml::ElementList buttons;
            document->QuerySelectorAll(buttons, ".button");
            for (int i = 0; i < 4; ++i) check(buttons[std::size_t(i)]->IsClassSet("selected") == (i == selected), "the yellow button must follow the game's cursor");
        }
        check(document->QuerySelector(".model")->GetInnerRML() == "DIABLO", "the model");
        check(document->QuerySelector(".choice")->GetInnerRML() == "AUTOMATIC", "the gearbox");
        check(document->QuerySelector(".engine")->IsClassSet("off"), "no rev counter while the engine is off");
        // Prompts are drawn as the active device's glyphs and plain names.
        lay_out(screen(0, 1), prompts_for(0), 0, window);
        Rml::ElementList glyphs, names;
        document->QuerySelectorAll(glyphs, ".hint .prompt-glyph");
        document->QuerySelectorAll(names, ".hint .prompt-name");
        check(glyphs.size() == 3 && names.size() == 1, "keyboard prompts show glyphs and a plain key name");
        lay_out(screen(0, 1), prompts_for(2), 0, window);
        glyphs.clear(); names.clear();
        document->QuerySelectorAll(glyphs, ".hint .prompt-glyph");
        document->QuerySelectorAll(names, ".hint .prompt-name");
        check(glyphs.size() == 5 && names.size() == 2, "mixed prompts show four separate glyphs and plain names");
        showroom::Snapshot quiet = screen(2, 1);
        quiet.engine_offered = false;
        quiet.mph = true;
        lay_out(quiet, prompts_for(0), 0, window);
        Rml::ElementList hints;
        document->QuerySelectorAll(hints, ".hint");
        check(hints.size() == 3, "no revving with the cartridge's engines");
        check(document->QuerySelector(".sprint")->GetInnerRML() == "0-60 MPH", "miles");
        for (int bar = 0; bar < 4; ++bar) {
            float low = 1, high = 0;
            for (int category = 0; category < 8; ++category) {
                const float share = ui::car_bar(category, ui::CarBar(bar), 0);
                low = std::min(low, share);
                high = std::max(high, share);
            }
            check(low == 0.25f && high == 1, "each bar runs from the weakest to the best car");
        }
        check(ui::car_bar(6, ui::CarBar::Torque, 0) == 1 && ui::car_bar(3, ui::CarBar::Speed, 0) == 1, "the Viper pulls hardest and the F1 is fastest");
        check(render.vertices > 100, "the rev counter draws");
    }
    Rml::Shutdown();
    std::printf(failures ? "%d failures\n" : "PASS showroom layout\n", failures);
    return failures != 0;
}
