// The shipped page of the replay and the photo mode, laid out by the real RmlUi at the
// window sizes that players use, with the longest button names. Nothing is drawn.
#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "lambo_canvas.h"
#include "lambo_replay_view.h"

using namespace lambo;
using viewer::Mode;

namespace {
int failures = 0;
std::string where;
void check(bool condition, const std::string& message) {
    if (condition) return;
    if (failures++ < 25) std::fprintf(stderr, "FAIL %s: %s\n", where.c_str(), message.c_str());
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
ui::Prompt names(std::vector<std::string> parts) {
    ui::Prompt out;
    for (std::string& part : parts) out.parts.push_back({"", false, std::move(part)});
    return out;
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
    Rml::Context* context = Rml::CreateContext("replay", {1920, 1080});
    Rml::ElementDocument* document = context->LoadDocument(argv[1]);
    if (!document) return 2;
    document->Show();
    {
        ui::ReplayView view(document);
        const ui::ReplayPrompts words{.play = names({"Space"}), .back = names({"Left Shift"}), .camera = names({"Not set"}), .car = names({"Not set"}),
            .photo = names({"Left Ctrl"}), .skip = names({"J", "L"}), .speed = names({"K", "I"}), .look = names({"A", "D", "W", "S"}),
            .move = names({"I", "K", "J", "L"}), .distance = names({"Not set"}), .settings = names({"I", "K", "J", "L"})};
        viewer::Status replay;
        replay.mode = Mode::Replay;
        replay.seconds = 75.25;
        replay.length = 599.9;
        replay.camera = "TRACKSIDE";
        replay.car = "MERCEDES CLK GTR";
        viewer::Status photo = replay;
        photo.mode = Mode::Photo;
        photo.saved = "Saved Lamborghini 2027-01-01 12.34.56 (2).png";
        const auto lay_out = [&](const viewer::Status& status, float aspect, Rml::Vector2i window) {
            context->SetDimensions(window);
            view.update(status, words, aspect, window);
            context->Update();
            context->Render();
        };
        const auto find = [&](const char* selector) { return document->QuerySelector(selector); };
        for (const Rml::Vector2i window : {Rml::Vector2i{640, 480}, {1280, 800}, {1920, 1080}, {1080, 1920}, {3440, 1440}})
            for (const float aspect : {0.0f, 4.0f / 3.0f})
                for (const viewer::Status* status : {&replay, &photo}) {
                    where = std::to_string(window.x) + "x" + std::to_string(window.y) + (status == &replay ? " replay" : " photo");
                    lay_out(*status, aspect, window);
                    std::vector<Box> boxes{box_of(find(".hints"), "hints")};
                    if (status == &replay) boxes.push_back(box_of(find(".bar"), "bar"));
                    else { boxes.push_back(box_of(find(".panel"), "panel")); boxes.push_back(box_of(find(".message"), "message")); }
                    for (const Box& box : boxes)
                        check(box.w > 1 && box.h > 1 && box.x >= -0.5f && box.y >= -0.5f && box.x + box.w <= float(window.x) + 0.5f && box.y + box.h <= float(window.y) + 0.5f, box.name + " leaves the window");
                    for (std::size_t a = 0; a < boxes.size(); ++a)
                        for (std::size_t b = a + 1; b < boxes.size(); ++b) {
                            const Box &p = boxes[a], &q = boxes[b];
                            check(std::min(p.x + p.w, q.x + q.w) - std::max(p.x, q.x) <= 1 || std::min(p.y + p.h, q.y + q.h) - std::max(p.y, q.y) <= 1, p.name + " covers " + q.name);
                        }
                    Rml::ElementList hints;
                    document->QuerySelectorAll(hints, ".hints .hint");
                    check(hints.size() == 7, "every control has its button");
                    for (Rml::Element* hint : hints) {
                        const Box box = box_of(hint, "");
                        check(std::abs(box.y - box_of(hints.front(), "").y) < 1.5f, "the buttons need two lines");
                        check(box.x >= 0 && box.x + box.w <= float(window.x), "the buttons leave the window");
                    }
                    for (const char* part : status == &replay ? std::vector<const char*>{".bar .camera", ".bar .car", ".bar .time", ".bar .tag"} : std::vector<const char*>{".message"})
                        check(words_width(find(part)) <= box_of(find(part), "").w, std::string(part) + " is too narrow");
                }
        where = "content";
        lay_out(replay, 0, {1920, 1080});
        check(find(".time")->GetInnerRML() == "1:15.3 / 9:59.9" && find(".speed")->GetInnerRML() == "1x", "time and speed");
        check(find(".panel")->IsClassSet("off") && find(".flash")->IsClassSet("off") && find(".message")->IsClassSet("off"), "nothing of the photo mode");
        replay.bar = false;
        lay_out(replay, 0, {1920, 1080});
        check(find(".bar")->IsClassSet("off") && find(".hints")->IsClassSet("off"), "the picture is free while it runs");
        photo.photo.row = viewer::Photo::Tilt;
        photo.photo.tilt = -12;
        photo.photo.blur = 3;
        lay_out(photo, 0, {1920, 1080});
        Rml::ElementList rows;
        document->QuerySelectorAll(rows, ".panel .row");
        check(rows.size() == 3 && rows[1]->IsClassSet("chosen") && !rows[0]->IsClassSet("chosen"), "the chosen row");
        check(rows[2]->GetChild(1)->GetInnerRML() == "30%", "the blur");
        photo.photo.panel = false;
        photo.saved.clear();
        lay_out(photo, 0, {1920, 1080});
        for (const char* part : {".bar", ".panel", ".hints", ".message", ".offer"}) check(find(part)->IsClassSet("off"), std::string(part) + " stays when the panel is hidden");
        viewer::Status over;
        over.offered = true;
        lay_out(over, 0, {1920, 1080});
        check(!find(".offer")->IsClassSet("off") && find(".bar")->IsClassSet("off"), "only the offer after a race");
    }
    Rml::Shutdown();
    std::printf(failures ? "%d failures\n" : "PASS replay layout\n", failures);
    return failures != 0;
}
