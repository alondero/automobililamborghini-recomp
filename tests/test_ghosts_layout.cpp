// The shipped ghosts page, laid out by the real RmlUi at the window sizes that players use,
// and driven with the keys that the frontend sends for a keyboard or a controller.
#include <RmlUi/Core.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "lambo_ghosts_view.h"

using namespace lambo;
using ui::GhostsAction;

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

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    NoRender render;
    Rml::SetRenderInterface(&render);
    if (!Rml::Initialise()) return 2;
    for (const char* font : {"LatoLatin-Regular.ttf", "LatoLatin-Bold.ttf", "LatoLatin-BoldItalic.ttf"})
        if (!Rml::LoadFontFace(std::string(argv[2]) + "/" + font)) return 2;
    if (!Rml::LoadFontFace(argv[3])) return 2;
    Rml::Context* context = Rml::CreateContext("ghosts", {1920, 1080});
    Rml::ElementDocument* document = context->LoadDocument(argv[1]);
    if (!document) return 2;
    {
        ui::GhostsView view(document);
        const ui::QuickRacePrompts prompts{ui::prompt_from_name("Arrow keys"), ui::prompt_from_name("Left Shift"), ui::prompt_from_name("Not set")};
        ui::GhostShelf empty;
        empty.settings = {"Off", "Best lap", "Chosen"};
        ui::GhostShelf shelf = empty;
        const course::Key first{"circuit-1", false, false, 30}, second{"circuit-6", true, true, 120, 60};
        for (int i = 0; i < 30; ++i) {
            ghost::Item item;
            item.path = "lap-" + std::to_string(i) + ".ghost";
            item.header = {i < 3 ? first : second, 0, "LAMBORGHINI COUNTACH", "WWWWWWWWWWWW", 3600 + i, 30, "Original"};
            item.imported = i % 2;
            shelf.items.push_back(item);
        }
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
        const auto text = [&](const char* selector) { return document->QuerySelector(selector)->GetInnerRML(); };
        using namespace Rml::Input;

        where = "empty";
        view.open(empty);
        document->Show();
        lay_out({1920, 1080});
        check(document->QuerySelector(".nothing")->IsVisible() && !view.item() && selected() == 0, "a page without laps says so");
        key(KI_DOWN);
        check(selected() == 13, "and goes on to IMPORT");
        key(KI_RIGHT);
        check(selected() == 16, "with nothing to export or delete");
        key(KI_RETURN);
        check(view.take_action() == GhostsAction::Back, "BACK leaves");

        where = "laps";
        view.open(shelf);
        lay_out({1920, 1080});
        key(KI_RIGHT);
        check(view.take_action() == GhostsAction::Setting && view.setting() == 1 && text(".setting .value") == "BEST LAP", "the setting changes");
        key(KI_DOWN);
        key(KI_RIGHT);
        check(text(".course .value") == "CIRCUIT 6, REVERSE, MIRRORED, 60/120 HZ", "the next course: " + text(".course .value"));
        for (int i = 0; i < 27; ++i) {
            key(KI_DOWN);
            check(view.item() == nullptr || view.item()->path == shelf.items[std::size_t(i + 3)].path, "every lap can be reached");
            check(all(".line.selected").size() == 1, "and is on the page");
        }
        key(KI_RETURN);
        check(view.take_action() == GhostsAction::Choose && view.item()->path == "lap-29.ghost", "a lap is chosen");
        ui::GhostShelf after = shelf;
        after.setting = 2;
        after.chosen[course::text(second)] = "lap-29.ghost";
        view.refresh(after, "This lap drives in the next Time Trial on this course.");
        context->Update();
        check(view.item()->path == "lap-29.ghost" && text(".line.selected .mark") == "CHOSEN", "the page stays at the lap and marks it");
        key(KI_DOWN);
        check(selected() == 12 && text(".race") == "RACE MY BEST LAP", "the button takes it back");
        key(KI_RIGHT);
        key(KI_RIGHT);
        key(KI_RETURN);
        check(view.take_action() == GhostsAction::Export, "a lap is exported");
        key(KI_RIGHT);
        key(KI_RETURN);
        check(view.take_action() == GhostsAction::None && text(".delete") == "REALLY DELETE?", "one press does not delete");
        key(KI_RIGHT);
        key(KI_LEFT);
        key(KI_RETURN);
        check(view.take_action() == GhostsAction::None, "nor one press after looking elsewhere");
        key(KI_RETURN);
        check(view.take_action() == GhostsAction::Delete && view.item()->path == "lap-29.ghost", "a second one does");
        after.items.pop_back();
        view.refresh(after, "Deleted.");
        check(view.item()->path == "lap-28.ghost", "the lap before it is next");

        for (const Rml::Vector2i window : {Rml::Vector2i{640, 480}, {1024, 768}, {1280, 800}, {1920, 1080}, {3440, 1440}, {1080, 1920}}) {
            where = std::to_string(window.x) + "x" + std::to_string(window.y);
            view.refresh(after, "This lap drives in the next Time Trial on this course.");
            lay_out(window);
            std::vector<Box> boxes;
            for (const char* part : {".heading", ".rows", ".laps", ".about", ".message", ".race", ".import", ".export", ".delete", ".leave", ".hints"})
                if (Rml::Element* element = document->QuerySelector(part); element->IsVisible()) boxes.push_back(box_of(element, part));
            check(boxes.size() == 11, "the parts of this page");
            for (const Box& box : boxes)
                check(box.w > 1 && box.h > 1 && box.x >= -0.5f && box.y >= -0.5f && box.x + box.w <= float(window.x) + 0.5f && box.y + box.h <= float(window.y) + 0.5f, box.name + " leaves the window");
            for (std::size_t a = 0; a < boxes.size(); ++a)
                for (std::size_t b = a + 1; b < boxes.size(); ++b) {
                    const Box &p = boxes[a], &q = boxes[b];
                    check(std::min(p.x + p.w, q.x + q.w) - std::max(p.x, q.x) <= 1 || std::min(p.y + p.h, q.y + q.h) - std::max(p.y, q.y) <= 1, p.name + " covers " + q.name);
                }
            for (Rml::Element* word : all(".value, .key, .button, .heading, .line div, .big, .figure"))
                if (word->IsVisible(true))
                    check(words_width(word) <= word->GetBox().GetSize(Rml::BoxArea::Content).x + 0.5f, "\"" + word->GetInnerRML() + "\" does not fit");
            const Box last = box_of(all(".line").back(), ""), frame = box_of(document->QuerySelector(".laps"), "");
            check(last.y + last.h <= frame.y + frame.h + 0.5f, "a lap leaves the list");
            const Box fact = box_of(all(".fact").back(), ""), card = box_of(document->QuerySelector(".about"), "");
            check(fact.y + fact.h <= card.y + card.h + 0.5f, "a fact leaves the card");
        }
    }
    Rml::Shutdown();
    std::printf(failures ? "%d failures\n" : "PASS ghosts layout\n", failures);
    return failures != 0;
}
