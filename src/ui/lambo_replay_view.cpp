#include "lambo_replay_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <utility>

#include "lambo_canvas.h"

namespace lambo::ui {
namespace {
using viewer::Mode;

std::string format(const char* pattern, auto... values) {
    char text[96];
    std::snprintf(text, sizeof(text), pattern, values...);
    return text;
}
std::string clock(double seconds) {
    const int tenths = int(std::max(0.0, seconds) * 10 + 0.5);
    return format("%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
}
std::string hint(const Prompt& prompt, const char* does) {
    return "<div class=\"hint\"><div class=\"pad\">" + prompt_html(prompt) + "</div><div class=\"does\">" + does + "</div></div>";
}
} // namespace

struct ReplayView::Impl {
    Rml::ElementDocument* document;
    std::unordered_map<std::string, Rml::Element*> parts;
    std::unordered_map<Rml::Element*, std::string> known;
    std::array<Rml::Element*, viewer::Photo::kRows> rows{}, values{};
    std::string shown_place;
    bool playing = false;

    explicit Impl(Rml::ElementDocument* from) : document(from) {
        for (const char* name : {"stand", "bar", "state", "speed", "fill", "time", "camera", "car", "panel", "offer", "hints", "message", "flash"}) {
            Rml::Element* element = document->QuerySelector("." + std::string(name));
            RMLUI_ASSERT(element);
            parts[name] = element;
        }
        Rml::ElementList found;
        document->QuerySelectorAll(found, ".panel .row");
        for (std::size_t i = 0; i < rows.size(); ++i) { rows[i] = found[i]; values[i] = found[i]->GetChild(1); }
        static_cast<Canvas*>(parts["state"])->paint = [this](Painter& p) {
            const float w = p.size.x, h = p.size.y;
            if (playing) {
                const Rml::Vector2f shape[3] = {{0, 0}, {w * 0.9f, h / 2}, {0, h}};
                p.convex(shape, {});
            } else {
                p.box({w * 0.08f, 0}, {w * 0.36f, h}, 1, {});
                p.box({w * 0.6f, 0}, {w * 0.88f, h}, 1, {});
            }
        };
    }

    void rml(Rml::Element* element, const std::string& text) {
        auto [at, made] = known.try_emplace(element);
        if (!made && at->second == text) return;
        at->second = text;
        element->SetInnerRML(text);
    }
    void rml(const char* name, const std::string& text) { rml(parts[name], text); }
    void show(const char* name, bool on) { if (parts[name]->IsClassSet("off") == on) parts[name]->SetClass("off", !on); }

    void place(float picture_aspect, Rml::Vector2i window) {
        float w = float(window.x), h = float(window.y);
        if (picture_aspect > 0.1f) {
            const float inner_w = std::min(w, h * picture_aspect);
            h = std::min(h, w / picture_aspect);
            w = inner_w;
        }
        const float size = std::max(7.0f, std::min(h / 45, w / 68));
        const std::string place = format("%.1f %.1f %.1f", w, h, size);
        if (std::exchange(shown_place, place) == place) return;
        Rml::Element* stand = parts["stand"];
        stand->SetProperty("left", format("%.1fpx", (float(window.x) - w) / 2));
        stand->SetProperty("top", format("%.1fpx", (float(window.y) - h) / 2));
        stand->SetProperty("width", format("%.1fpx", w));
        stand->SetProperty("height", format("%.1fpx", h));
        stand->SetProperty("font-size", format("%.2fpx", size));
    }

    void update(const viewer::Status& now, const ReplayPrompts& prompts) {
        const bool replay = now.mode == Mode::Replay, photo = now.mode == Mode::Photo;
        show("bar", replay && now.bar);
        show("panel", photo && now.photo.panel);
        show("offer", now.mode == Mode::Off && now.offered);
        show("hints", (replay && now.bar) || (photo && now.photo.panel));
        show("message", !now.saved.empty());
        show("flash", now.flash);
        rml("message", Rml::StringUtilities::EncodeRml(now.saved));
        if (now.offered) rml("offer", hint(prompts.car, "Watch replay"));
        if (replay) {
            if (std::exchange(playing, now.playing) != now.playing) static_cast<Canvas*>(parts["state"])->redraw();
            constexpr std::array speeds{"0.25x", "0.5x", "1x"};
            rml("speed", speeds[std::size_t(std::clamp(now.speed, 0, 2))]);
            rml("time", clock(now.seconds) + " / " + clock(now.length));
            rml("camera", now.camera);
            rml("car", Rml::StringUtilities::EncodeRml(now.car));
            parts["fill"]->SetProperty("width", format("%.2f%%", 100 * std::clamp(now.seconds / std::max(now.length, 0.01), 0.0, 1.0)));
            std::string text = hint(prompts.play, now.playing ? "Pause" : "Play") + hint(prompts.skip, "5 seconds") + hint(prompts.speed, "Speed") +
                hint(prompts.camera, "Camera") + hint(prompts.car, "Car") + hint(prompts.photo, "Photo mode");
            rml("hints", text + hint(prompts.back, "Leave"));
        }
        if (photo) {
            const viewer::Photo& p = now.photo;
            for (int i = 0; i < viewer::Photo::kRows; ++i) rows[std::size_t(i)]->SetClass("chosen", i == p.row);
            rml(values[viewer::Photo::View], format("%.0f&#176;", p.view));
            rml(values[viewer::Photo::Tilt], format("%.0f&#176;", p.tilt));
            rml(values[viewer::Photo::Blur], p.blur ? format("%d%%", p.blur * 10) : "Off");
            rml("hints", hint(prompts.play, "Take picture") + hint(prompts.look, "Turn") + hint(prompts.move, "Move") + hint(prompts.distance, "Distance") +
                hint(prompts.settings, "Settings") + hint(prompts.photo, "Hide") + hint(prompts.back, "Back"));
        }
    }
};

ReplayView::ReplayView(Rml::ElementDocument* document) : impl_(std::make_unique<Impl>(document)) {}
ReplayView::~ReplayView() = default;
void ReplayView::update(const viewer::Status& status, const ReplayPrompts& prompts, float picture_aspect, Rml::Vector2i window) {
    impl_->place(picture_aspect, window);
    impl_->update(status, prompts);
}

} // namespace lambo::ui
