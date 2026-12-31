#pragma once
// An RmlUi element that draws smooth vector shapes: <hud-canvas>. Every edge fades over
// one pixel, so it needs no multisampling and no textures.
#include <RmlUi/Core.h>

#include <functional>
#include <span>
#include <vector>

namespace lambo::ui {

struct Ink {
    float r = 1, g = 1, b = 1, a = 1; // 0 to 1, not premultiplied
    Ink fade(float share) const { return {r, g, b, a * share}; }
};
Ink mix(const Ink& from, const Ink& to, float share);

class Painter {
public:
    Painter(Rml::Mesh& mesh, Rml::Vector2f size, float em, float opacity) : size(size), em(em), mesh_(mesh), opacity_(opacity) {}

    const Rml::Vector2f size; // pixels
    const float em;           // the element's font size

    void line(std::span<const Rml::Vector2f> points, float width, const Ink& ink, bool closed = false);
    // Radians, clockwise from the right. The colour runs from `from` to `to`.
    void arc(Rml::Vector2f center, float radius, float width, float begin, float end, const Ink& from, const Ink& to);
    void arc(Rml::Vector2f center, float radius, float width, float begin, float end, const Ink& ink) { arc(center, radius, width, begin, end, ink, ink); }
    void convex(std::span<const Rml::Vector2f> points, const Ink& ink);
    void disc(Rml::Vector2f center, float radius, const Ink& ink);
    void box(Rml::Vector2f low, Rml::Vector2f high, float radius, const Ink& ink);

private:
    int vertex(Rml::Vector2f at, const Ink& ink, float cover);
    void quad(int a, int b, int c, int d);
    Rml::Mesh& mesh_;
    float opacity_;
};

class Canvas final : public Rml::Element {
public:
    explicit Canvas(const Rml::String& tag) : Rml::Element(tag) {}
    std::function<void(Painter&)> paint;
    void redraw() { dirty_ = true; }

    static void register_element(); // after Rml::Initialise, before a document that uses it

protected:
    void OnRender() override;
    void OnResize() override { dirty_ = true; }

private:
    Rml::Geometry geometry_;
    float opacity_ = -1;
    bool dirty_ = true;
};

} // namespace lambo::ui
