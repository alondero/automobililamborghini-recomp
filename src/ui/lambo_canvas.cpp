#include "lambo_canvas.h"

#include <algorithm>
#include <cmath>

namespace lambo::ui {
namespace {
constexpr float kFeather = 0.5f; // pixels to each side of an edge
constexpr float kPi = 3.14159265f;
constexpr float kLongestMiter = 2.5f;

Rml::Vector2f normal(Rml::Vector2f from, Rml::Vector2f to) {
    const Rml::Vector2f along = to - from;
    const float length = std::hypot(along.x, along.y);
    return length > 1e-4f ? Rml::Vector2f(-along.y / length, along.x / length) : Rml::Vector2f(0, 0);
}

int arc_steps(float radius, float angle) {
    return std::clamp(int(std::ceil(std::fabs(angle) * std::sqrt(std::max(radius, 1.0f)) * 1.2f)), 2, 128);
}
} // namespace

Ink mix(const Ink& from, const Ink& to, float share) {
    const auto between = [share](float a, float b) { return a + (b - a) * share; };
    return {between(from.r, to.r), between(from.g, to.g), between(from.b, to.b), between(from.a, to.a)};
}

int Painter::vertex(Rml::Vector2f at, const Ink& ink, float cover) {
    const float alpha = std::clamp(ink.a * cover * opacity_, 0.0f, 1.0f);
    const auto channel = [alpha](float value) { return Rml::byte(std::lround(std::clamp(value, 0.0f, 1.0f) * alpha * 255.0f)); };
    Rml::Vertex out;
    out.position = at;
    out.colour = Rml::ColourbPremultiplied(channel(ink.r), channel(ink.g), channel(ink.b), Rml::byte(std::lround(alpha * 255.0f)));
    out.tex_coord = {0, 0};
    mesh_.vertices.push_back(out);
    return int(mesh_.vertices.size()) - 1;
}

void Painter::quad(int a, int b, int c, int d) {
    for (const int index : {a, b, c, a, c, d}) mesh_.indices.push_back(index);
}

void Painter::line(std::span<const Rml::Vector2f> points, float width, const Ink& ink, bool closed) {
    const int count = int(points.size());
    if (count < 2 || !(width > 0)) return;
    // Thinner than a pixel is a fainter pixel.
    const float cover = std::min(1.0f, width), half = std::max(width, 1.0f) / 2;
    int previous = -1, first = -1;
    for (int i = 0; i < count; ++i) {
        const bool start = !closed && i == 0, end = !closed && i == count - 1;
        const Rml::Vector2f before = start ? normal(points[0], points[1]) : normal(points[std::size_t((i + count - 1) % count)], points[std::size_t(i)]);
        const Rml::Vector2f after = end ? before : normal(points[std::size_t(i)], points[std::size_t((i + 1) % count)]);
        Rml::Vector2f side = before + after;
        const float length = std::hypot(side.x, side.y);
        side = length > 1e-3f ? side / length : after;
        const float share = side.x * after.x + side.y * after.y;
        side = side * std::min(kLongestMiter, 1.0f / std::max(share, 1e-3f));
        const int base = vertex(points[std::size_t(i)] - side * (half + kFeather), ink, 0);
        vertex(points[std::size_t(i)] - side * std::max(0.0f, half - kFeather), ink, cover);
        vertex(points[std::size_t(i)] + side * std::max(0.0f, half - kFeather), ink, cover);
        vertex(points[std::size_t(i)] + side * (half + kFeather), ink, 0);
        if (previous >= 0) for (int k = 0; k < 3; ++k) quad(previous + k, base + k, base + k + 1, previous + k + 1);
        else first = base;
        previous = base;
    }
    if (closed) for (int k = 0; k < 3; ++k) quad(previous + k, first + k, first + k + 1, previous + k + 1);
}

void Painter::arc(Rml::Vector2f center, float radius, float width, float begin, float end, const Ink& from, const Ink& to) {
    if (!(end > begin) || !(radius > 0)) return;
    const int steps = arc_steps(radius, end - begin);
    const float inner = std::max(0.0f, radius - width / 2), outer = radius + width / 2;
    const float radii[4] = {std::max(0.0f, inner - kFeather), inner + kFeather, outer - kFeather, outer + kFeather};
    int previous = -1;
    for (int i = 0; i <= steps; ++i) {
        const float share = float(i) / float(steps), angle = begin + (end - begin) * share;
        const Rml::Vector2f way(std::cos(angle), std::sin(angle));
        const Ink ink = mix(from, to, share);
        const int base = vertex(center + way * radii[0], ink, 0);
        vertex(center + way * radii[1], ink, 1);
        vertex(center + way * radii[2], ink, 1);
        vertex(center + way * radii[3], ink, 0);
        if (previous >= 0) for (int k = 0; k < 3; ++k) quad(previous + k, base + k, base + k + 1, previous + k + 1);
        previous = base;
    }
}

void Painter::convex(std::span<const Rml::Vector2f> points, const Ink& ink) {
    const int count = int(points.size());
    if (count < 3) return;
    float area = 0;
    for (int i = 0; i < count; ++i) {
        const auto& a = points[std::size_t(i)];
        const auto& b = points[std::size_t((i + 1) % count)];
        area += a.x * b.y - b.x * a.y;
    }
    const float outward = area > 0 ? -1.0f : 1.0f;
    const int base = int(mesh_.vertices.size());
    for (int i = 0; i < count; ++i) {
        const Rml::Vector2f before = normal(points[std::size_t((i + count - 1) % count)], points[std::size_t(i)]);
        const Rml::Vector2f after = normal(points[std::size_t(i)], points[std::size_t((i + 1) % count)]);
        Rml::Vector2f side = before + after;
        const float length = std::hypot(side.x, side.y);
        side = length > 1e-3f ? side / length : after;
        side = side * (outward * std::min(kLongestMiter, 1.0f / std::max(side.x * after.x + side.y * after.y, 1e-3f)));
        vertex(points[std::size_t(i)] - side * kFeather, ink, 1);
        vertex(points[std::size_t(i)] + side * kFeather, ink, 0);
    }
    for (int i = 1; i + 1 < count; ++i) for (const int index : {0, i, i + 1}) mesh_.indices.push_back(base + index * 2);
    for (int i = 0; i < count; ++i) {
        const int next = (i + 1) % count;
        quad(base + i * 2, base + next * 2, base + next * 2 + 1, base + i * 2 + 1);
    }
}

void Painter::disc(Rml::Vector2f center, float radius, const Ink& ink) {
    const int steps = std::max(12, arc_steps(radius, 2 * kPi));
    std::vector<Rml::Vector2f> points;
    for (int i = 0; i < steps; ++i) {
        const float angle = 2 * kPi * float(i) / float(steps);
        points.push_back(center + Rml::Vector2f(std::cos(angle), std::sin(angle)) * radius);
    }
    convex(points, ink);
}

void Painter::box(Rml::Vector2f low, Rml::Vector2f high, float radius, const Ink& ink) {
    if (!(high.x > low.x) || !(high.y > low.y)) return;
    radius = std::clamp(radius, 0.0f, std::min(high.x - low.x, high.y - low.y) / 2);
    std::vector<Rml::Vector2f> points;
    if (radius < 0.5f) {
        points = {low, {high.x, low.y}, high, {low.x, high.y}};
    } else {
        const Rml::Vector2f centers[4] = {{high.x - radius, high.y - radius}, {low.x + radius, high.y - radius},
                                          {low.x + radius, low.y + radius}, {high.x - radius, low.y + radius}};
        const int steps = std::max(2, arc_steps(radius, kPi / 2));
        for (int corner = 0; corner < 4; ++corner)
            for (int i = 0; i <= steps; ++i) {
                const float angle = kPi / 2 * (float(corner) + float(i) / float(steps));
                const Rml::Vector2f at = centers[corner] + Rml::Vector2f(std::cos(angle), std::sin(angle)) * radius;
                if (points.empty() || std::hypot(at.x - points.back().x, at.y - points.back().y) > 0.01f) points.push_back(at);
            }
        if (std::hypot(points.front().x - points.back().x, points.front().y - points.back().y) <= 0.01f) points.pop_back();
    }
    convex(points, ink);
}

void Canvas::OnRender() {
    Rml::Element::OnRender();
    if (!paint) return;
    const float opacity = GetComputedValues().opacity();
    if (dirty_ || opacity != opacity_) {
        dirty_ = false;
        opacity_ = opacity;
        Rml::Mesh mesh = geometry_.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        const Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
        Painter painter(mesh, size, GetComputedValues().font_size(), opacity);
        if (size.x > 0 && size.y > 0) paint(painter);
        geometry_ = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    if (geometry_) geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

void Canvas::register_element() {
    static Rml::ElementInstancerGeneric<Canvas> instancer;
    Rml::Factory::RegisterElementInstancer("hud-canvas", &instancer);
}

} // namespace lambo::ui
