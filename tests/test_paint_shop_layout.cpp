// The shipped paint shop page, laid out by the real RmlUi and driven with the keys that the
// frontend sends for a keyboard or a controller.
#include <RmlUi/Core.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "lambo_config.h"
#include "lambo_paint_shop_view.h"

using namespace lambo;
using paint_shop::Row;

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
}
namespace lambo::config { bool car_select_info() { return false; } }

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    NoRender render;
    Rml::SetRenderInterface(&render);
    if (!Rml::Initialise()) return 2;
    for (const char* font : {"LatoLatin-Regular.ttf", "LatoLatin-Bold.ttf", "LatoLatin-BoldItalic.ttf"})
        if (!Rml::LoadFontFace(std::string(argv[2]) + "/" + font)) return 2;
    if (!Rml::LoadFontFace(argv[3])) return 2;
    Rml::Context* context = Rml::CreateContext("paint_shop", {1920, 1080});
    Rml::ElementDocument* document = context->LoadDocument(argv[1]);
    if (!document) return 2;
    {
        ui::PaintShopView view(document);
        const ui::QuickRacePrompts prompts{ui::prompt_from_name("Arrow keys"), ui::prompt_from_name("Left Shift"), ui::prompt_from_name("Not set")};
        const auto lay_out = [&](Rml::Vector2i window, bool over_car, bool reflections) {
            context->SetDimensions(window);
            view.update(window, prompts, over_car, reflections);
            context->Update();
            context->Render();
        };
        const auto key = [&](Rml::Input::KeyIdentifier id) { context->ProcessKeyDown(id, 0); context->Update(); };
        const auto all = [&](const char* selector) { Rml::ElementList list; document->QuerySelectorAll(list, selector); return list; };
        const auto shown = [&](const char* selector) { return document->QuerySelector(selector)->IsVisible(true); };
        const auto selected = [&] {
            const auto list = all(".place.selected");
            check(list.size() == 1, "one line is selected");
            return list.empty() ? -1 : list.front()->GetAttribute<int>("data-place", -1);
        };
        using namespace Rml::Input;

        where = "keys";
        view.open({}, 2);
        document->Show();
        lay_out({1920, 1080}, false, true);
        check(all(".row").size() == std::size_t(paint_shop::kRows) && selected() == 0, "a line for each choice");
        check(shown(".about.stock") && !shown(".sheet") && !shown(".about.own"), "the game's own paint has no sample");
        key(KI_DOWN);
        key(KI_DOWN);
        check(selected() == paint_shop::kRows, "lines without a use are passed over");
        key(KI_UP);
        key(KI_RIGHT);
        check(view.garage().cars[2].own && shown(".sheet") && shown(".about.own") && !shown(".about.stock"), "paint of the player's own shows a sample");
        check(!shown(".about.needs"), "finishes can be seen");
        lay_out({1920, 1080}, false, false);
        check(shown(".about.needs"), "without reflections the page says so");
        std::vector<bool> reached(std::size_t(paint_shop::kRows) + 1);
        for (int i = 0; i <= paint_shop::kRows; ++i) { reached[std::size_t(selected())] = true; key(KI_DOWN); }
        check(std::count(reached.begin(), reached.end(), true) == paint_shop::kRows + 1, "every line can be reached");
        for (const auto id : {KI_ESCAPE, KI_F15, KI_F}) { key(id); check(view.take_back() && !view.take_back(), "back leaves once"); }
        while (selected() != paint_shop::kRows) key(KI_DOWN);
        key(KI_RETURN);
        check(view.take_back(), "and so does its button");

        for (const bool over_car : {false, true})
            for (const Rml::Vector2i window : {Rml::Vector2i{640, 480}, {1024, 768}, {1280, 800}, {1920, 1080}, {3440, 1440}, {1080, 1920}}) {
                where = std::to_string(window.x) + "x" + std::to_string(window.y) + (over_car ? " over the car" : "");
                lay_out(window, over_car, false);
                std::vector<Box> boxes;
                for (const char* part : {".heading", ".rows", ".sample", ".button.back", ".hints"})
                    if (shown(part)) boxes.push_back(box_of(document->QuerySelector(part), part));
                check(boxes.size() == (over_car ? 4u : 5u), "the parts of this page");
                for (const Box& box : boxes) {
                    check(box.w > 1 && box.h > 1 && box.x >= -0.5f && box.y >= -0.5f && box.x + box.w <= float(window.x) + 0.5f && box.y + box.h <= float(window.y) + 0.5f, box.name + " leaves the window");
                    if (over_car && window.x > window.y) check(box.x + box.w < float(window.x) * 0.55f, box.name + " covers the car");
                }
                for (std::size_t a = 0; a < boxes.size(); ++a)
                    for (std::size_t b = a + 1; b < boxes.size(); ++b) {
                        const Box &p = boxes[a], &q = boxes[b];
                        check(p.x + p.w <= q.x + 0.5f || q.x + q.w <= p.x + 0.5f || p.y + p.h <= q.y + 0.5f || q.y + q.h <= p.y + 0.5f, p.name + " touches " + q.name);
                    }
                const Box rows = box_of(document->QuerySelector(".rows"), "rows");
                for (Rml::Element* row : all(".row")) {
                    const Box box = box_of(row, "row");
                    check(box.y + box.h <= rows.y + rows.h + 0.5f, "a line leaves the list");
                }
                // Every word that a line can show fits between its arrows.
                while (selected() != 0) key(KI_DOWN);
                for (int place = 0; place < paint_shop::kRows; ++place) {
                    for (int i = 0; i < 17; ++i) {
                        Rml::Element* value = all(".row .value")[std::size_t(place)];
                        check(float(Rml::ElementUtilities::GetStringWidth(value, value->GetInnerRML())) <= value->GetBox().GetSize().x + 0.5f, "too long: " + value->GetInnerRML());
                        if (place != int(Row::Paint)) key(KI_RIGHT);
                        if (place == int(Row::Car) && !view.garage().cars[std::size_t(i % 8)].own) { key(KI_DOWN); key(KI_RIGHT); key(KI_UP); }
                    }
                    key(KI_DOWN);
                }
            }
    }
    Rml::Shutdown();
    if (failures) std::fprintf(stderr, "%d checks failed\n", failures);
    else std::puts("paint shop layout ok");
    return failures != 0;
}
