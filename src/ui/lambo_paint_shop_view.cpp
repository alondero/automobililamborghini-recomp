#include "lambo_paint_shop_view.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <utility>

namespace lambo::ui {
namespace {
using namespace paint_shop;
constexpr int kBack = kRows, kPlaces = kRows + 1;

std::string number(const char* format, auto... values) {
    char text[96];
    std::snprintf(text, sizeof(text), format, values...);
    return text;
}
std::string css(Rgb color) { return number("#%02x%02x%02x", color.r, color.g, color.b); }
Rgb toward(Rgb from, Rgb to, float share) {
    const auto mix = [&](int a, int b) { return std::uint8_t(float(a) + float(b - a) * share); };
    return {mix(from.r, to.r), mix(from.g, to.g), mix(from.b, to.b)};
}
} // namespace

struct PaintShopView::Impl : Rml::EventListener {
    Rml::ElementDocument* document;
    Rml::Element *stand, *hints;
    std::array<Rml::Element*, kPlaces> places{};
    std::array<Rml::Element*, kRows> values{};
    Editor editor;
    int cursor = 0;
    bool back = false;
    std::string shown_place, shown_hints;

    explicit Impl(Rml::ElementDocument* from) : document(from) {
        stand = document->QuerySelector(".stand");
        hints = document->QuerySelector(".hints");
        std::string rows;
        for (int i = 0; i < kRows; ++i)
            rows += "<div class=\"row place\" data-place=\"" + std::to_string(i) + "\"><div class=\"key\">" + title(Row(i)) +
                "</div><div class=\"less\" data-step=\"-1\">&lt;</div><div class=\"value\"/><div class=\"more\" data-step=\"1\">&gt;</div></div>";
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

    bool usable(int place) const { return place == kBack || editor.usable(Row(place)); }
    void move(int direction) {
        do cursor = (cursor + direction + kPlaces) % kPlaces; while (!usable(cursor));
        show();
    }
    void across(int direction) {
        if (cursor < kRows) editor.step(Row(cursor), direction);
        show();
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event == Rml::EventId::Keydown) {
            using namespace Rml::Input;
            switch (event.GetParameter<int>("key_identifier", 0)) {
            case KI_UP: move(-1); break;
            case KI_DOWN: move(1); break;
            case KI_LEFT: across(-1); break;
            case KI_RIGHT: across(1); break;
            case KI_RETURN: case KI_NUMPADENTER:
                if (cursor == kBack) back = true;
                else across(1);
                break;
            case KI_F:          // the frontend's Apply action
            case KI_ESCAPE: case KI_F15: back = true; break;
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
        if (at == kBack) back = true;
        else across(step ? step : 1);
    }

    void show() {
        for (int i = 0; i < kPlaces; ++i) {
            places[std::size_t(i)]->SetClass("selected", i == cursor);
            places[std::size_t(i)]->SetClass("locked", !usable(i));
        }
        for (int i = 0; i < kRows; ++i) values[std::size_t(i)]->SetInnerRML(Rml::StringUtilities::EncodeRml(editor.value(Row(i))));
        const Coat& coat = editor.coat();
        stand->SetClass("original", !coat.own);
        // A sheet of metal in this paint, lit from above.
        constexpr Rgb white{255, 255, 255}, black{0, 0, 0};
        const std::size_t finish = std::size_t(coat.finish);
        constexpr std::array glare{0.55f, 0.75f, 0.65f, 0.08f}, shade{0.45f, 0.55f, 0.35f, 0.25f};
        const Rgb edge = coat.finish == Finish::Pearl ? Rgb{coat.color.b, coat.color.r, coat.color.g} : coat.color;
        document->QuerySelector(".sheet")->SetProperty("decorator", "vertical-gradient(" + css(toward(edge, white, glare[finish])) + " " + css(coat.color) + ")");
        document->QuerySelector(".sheet-foot")->SetProperty("decorator", "vertical-gradient(" + css(coat.color) + " " + css(toward(coat.color, black, shade[finish])) + ")");
    }

    void place(Rml::Vector2i window, bool over_car) {
        const float height = float(window.y), used = std::min(float(window.x), height * 16 / 9);
        const std::string now = number("%d %d %d", window.x, window.y, int(over_car));
        if (now == shown_place) return;
        shown_place = now;
        document->SetClass("over-car", over_car);
        // The page is laid out for at least 60 by 45 letters, like the quick race page.
        const float em = std::min(height / 45, used / 60);
        stand->SetProperty("left", number("%.2fpx", (float(window.x) - used) / 2));
        stand->SetProperty("top", number("%.2fpx", (height - 45 * em) / 2));
        stand->SetProperty("width", number("%.2fpx", used));
        stand->SetProperty("height", number("%.2fpx", 45 * em));
        stand->SetProperty("font-size", number("%.3fpx", em));
    }
};

PaintShopView::PaintShopView(Rml::ElementDocument* document) : impl_(std::make_unique<Impl>(document)) {}
PaintShopView::~PaintShopView() = default;

void PaintShopView::open(const Garage& garage, int car) {
    impl_->editor = Editor(garage, car);
    impl_->cursor = 0;
    impl_->back = false;
    impl_->show();
}
void PaintShopView::update(Rml::Vector2i window, const QuickRacePrompts& prompts, bool over_car, bool reflections) {
    impl_->place(window, over_car);
    impl_->stand->SetClass("dull", !reflections);
    const auto hint = [](const Prompt& prompt, const char* words) {
        std::string key = prompt_html(prompt);
        if (key.empty()) key = "<span class=\"prompt-name\">Not set</span>";
        return "<div class=\"hint\"><div class=\"hint-key\">" + key + "</div>" + words + "</div>";
    };
    const std::string hints = hint(prompts.choose, "Choose") + hint(prompts.back, "Back");
    if (hints != impl_->shown_hints) impl_->hints->SetInnerRML(impl_->shown_hints = hints);
}
const Garage& PaintShopView::garage() const { return impl_->editor.garage(); }
bool PaintShopView::take_back() { return std::exchange(impl_->back, false); }

} // namespace lambo::ui
