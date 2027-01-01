#include "lambo_vfx.h"

#include <algorithm>
#include <cmath>

namespace lambo::vfx {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kGravity = 1.1f; // units for each update, twice

float length(Point p) { return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); }
float mix(float a, float b, float t) { return a + (b - a) * t; }

std::uint32_t pack(float r, float g, float b, float a) {
    const auto byte = [](float v) { return std::uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return byte(r) << 24 | byte(g) << 16 | byte(b) << 8 | byte(a);
}

// The distance along the view, or a negative number for what cannot be seen.
float depth(const View& view, Point p, float farthest) {
    const Point to = p - view.eye;
    const float along = to.x * view.forward_x + to.z * view.forward_z;
    // Wider than any field of view. The view starts behind the eye, as in the game.
    if (along < -100.0f || along > farthest || std::fabs(to.x * view.forward_z - to.z * view.forward_x) > along * 2.5f + 600.0f) return -1.0f;
    return along + 100.0f;
}

void add_shape(Mesh& mesh, std::initializer_list<Vertex> vertices, std::initializer_list<std::uint8_t> indices, std::uint32_t opacity = 255) {
    mesh.shapes.push_back({std::uint32_t(mesh.vertices.size()), std::uint32_t(vertices.size()), std::uint32_t(mesh.indices.size()), std::uint32_t(indices.size()), opacity});
    mesh.vertices.insert(mesh.vertices.end(), vertices);
    mesh.indices.insert(mesh.indices.end(), indices);
}

// A disc that fades to nothing at its edge: a middle, a ring at half the radius and the rim.
template <class Color>
void add_disc(Mesh& mesh, Point middle, Point right, Point up, float turn, Color color) {
    constexpr int kSides = 6;
    static_assert(1 + 2 * kSides == kShapeVertices);
    mesh.shapes.push_back({std::uint32_t(mesh.vertices.size()), kShapeVertices, std::uint32_t(mesh.indices.size()), kSides * 9, 255});
    mesh.vertices.push_back({middle, color(0.0f, 0.0f)});
    for (float radius : {0.55f, 1.0f}) {
        for (int i = 0; i < kSides; ++i) {
            const float angle = turn + (float(i) + (radius < 1.0f ? 0.0f : 0.5f)) * 2.0f * kPi / kSides;
            const float x = std::cos(angle) * radius, y = std::sin(angle) * radius;
            mesh.vertices.push_back({middle + right * x + up * y, color(radius, y)});
        }
    }
    for (int i = 0; i < kSides; ++i) {
        const auto a = std::uint8_t(1 + i), b = std::uint8_t(1 + (i + 1) % kSides);
        const auto c = std::uint8_t(1 + kSides + i), d = std::uint8_t(1 + kSides + (i + 1) % kSides);
        for (std::uint8_t index : {std::uint8_t(0), a, b, a, c, b, b, c, d}) mesh.indices.push_back(index);
    }
}

} // namespace

float tire_stress(const Wheel& wheel) {
    if (!wheel.grounded) return 0.0f;
    // Tires slip in every fast corner: over an ordinary lap a quarter of the time by more than 0.12, and a tenth by
    // more than 0.75. The original draws only above 0.96, or a spin of 1.65. docs/modern-effects.md.
    return std::clamp(std::max((wheel.slip - 0.75f) / 0.2f, (wheel.spin - 1.0f) / 3.0f), 0.0f, 1.0f);
}

bool same_corner(const Touch& a, const Touch& b) {
    const Point apart = a.at - b.at;
    return a.car == b.car && std::fabs(apart.x) + std::fabs(apart.y) + std::fabs(apart.z) < 90.0f;
}

float Effects::random() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return float(seed_ >> 8) / 16777216.0f;
}

void Effects::reset() {
    puffs_.clear();
    sparks_.clear();
    marks_.clear();
    next_mark_ = 0;
    flames_ = {};
    last_ = {};
    trails_ = {};
    seed_ = 1;
}

void Effects::burn(int number, const Car& car) {
    Flame& flame = flames_[std::size_t(number)];
    if (flame.left > 0) --flame.left;
    const Car& last = last_[std::size_t(number)];
    if (!last.present) return;
    const int fastest = std::max(car.engine_speed, last.engine_speed);
    if (fastest <= kFlameEngineSpeed) return;
    const bool shifted = car.gear != last.gear && car.gear != 0 && last.gear != 0;
    const bool lifted = last.throttle > 0.6f && car.throttle < 0.3f;
    if (!shifted && !lifted) return;
    flame.left = kFlameUpdates;
    flame.strength = std::clamp(0.65f + float(fastest - kFlameEngineSpeed) / 4000.0f, 0.65f, 1.0f);
    flame.seed = seed_;
    ++counters_.flames;
}

void Effects::smoke(const Car& car, int index, bool wet) {
    const Wheel& wheel = car.wheels[std::size_t(index)];
    if (!wheel.grounded) return;
    const bool road = wheel.surface == 0;
    // Loose ground is thrown up by speed alone.
    // A tire leaves a faint mark before it smokes.
    float amount = std::max(tire_stress(wheel) - 0.35f, 0.0f) / 0.65f;
    if (!road) amount = std::max(amount, std::clamp((car.speed - 25.0f) / 120.0f, 0.0f, 0.8f));
    if (wet) amount *= 0.35f;
    if (amount <= 0.02f || random() > 0.35f + amount) return;
    Puff puff;
    const auto spread = [&](float size) { return (random() - 0.5f) * 2.0f * size; };
    // A fast car moves far in one update. Wider and thinner puffs along its way make a trail, not a row of balls.
    const float wide = std::min(length(car.velocity) * 0.4f, 110.0f);
    puff.at = wheel.ground - car.velocity * random() + Point{spread(12), 14, spread(12)};
    puff.velocity = car.velocity * (road ? 0.12f : 0.2f) + Point{spread(1.6f), 1.4f + random() * 1.4f, spread(1.6f)};
    puff.radius = 26.0f + random() * 14.0f + wide;
    puff.growth = (road ? 3.4f : 2.8f) + random() * 1.6f;
    puff.opacity = (road ? 0.42f : 0.5f) * (0.35f + 0.65f * amount) * (1.0f - wide / 220.0f);
    puff.life = int((road ? 30.0f : 22.0f) + random() * 16.0f);
    const float shade = (0.9f + random() * 0.1f) * (car.dark ? 0.55f : 1.0f);
    puff.color = road ? pack(0.86f * shade, 0.87f * shade, 0.9f * shade, 0) : pack(0.62f * shade, 0.52f * shade, 0.38f * shade, 0);
    if (puffs_.size() == kPuffs) puffs_.erase(puffs_.begin());
    puffs_.push_back(puff);
    ++counters_.smoke_puffs;
}

void Effects::mark(int number, const Car& car, int index, bool wet) {
    constexpr float kHalfWidth = 14.0f, kShortest = 24.0f, kLongest = 400.0f;
    const Wheel& wheel = car.wheels[std::size_t(index)];
    Trail& trail = trails_[std::size_t(number)][std::size_t(index)];
    const float stress = wheel.surface == 0 ? tire_stress(wheel) : 0.0f;
    if (stress <= 0.0f) { trail.open = false; return; }
    if (!trail.open) {
        // The edges come with the first direction of travel.
        trail = {true, wheel.ground, wheel.ground, wheel.ground};
        return;
    }
    Point along = wheel.ground - trail.at;
    const float reach = std::sqrt(along.x * along.x + along.z * along.z);
    if (reach < kShortest) return;
    if (reach > kLongest) { trail.open = false; return; } // the car was put somewhere else
    const Point side{along.z / reach * kHalfWidth, 0, -along.x / reach * kHalfWidth};
    if (trail.left.x == trail.at.x && trail.left.z == trail.at.z) { trail.left = trail.at + side; trail.right = trail.at - side; }
    const Mark mark{{trail.left, trail.right, wheel.ground + side, wheel.ground - side}, (0.08f + 0.57f * stress) * (wet ? 0.4f : 1.0f)};
    if (marks_.size() < kMarks) marks_.push_back(mark);
    else marks_[next_mark_] = mark;
    next_mark_ = (next_mark_ + 1) % kMarks;
    trail = {true, wheel.ground, mark.corner[2], mark.corner[3]};
    ++counters_.skid_quads;
}

void Effects::spark(const Touch& touch) {
    if (!(touch.strength > 6.0f)) return;
    const int count = std::min(4 + int(touch.strength / 5.0f), 16);
    for (int i = 0; i < count && sparks_.size() < kSparks; ++i) {
        const float carry = 0.35f + random() * 0.5f, push = 3.0f + random() * 12.0f;
        Spark spark;
        spark.floor = touch.at.y + 2.0f;
        spark.at = touch.at + Point{(random() - 0.5f) * 20.0f, 18.0f + random() * 34.0f, (random() - 0.5f) * 20.0f};
        spark.velocity = touch.velocity * carry + touch.away * push +
            Point{(random() - 0.5f) * 14.0f, 4.0f + random() * 15.0f, (random() - 0.5f) * 14.0f};
        spark.life = 9 + int(random() * 13.0f);
        sparks_.push_back(spark);
        ++counters_.sparks;
    }
}

void Effects::step(const std::array<Car, kCars>& cars, const std::vector<Touch>& touches, bool wet) {
    std::erase_if(puffs_, [](const Puff& puff) { return puff.age + 1 >= puff.life; });
    for (Puff& puff : puffs_) {
        ++puff.age;
        puff.at = puff.at + puff.velocity;
        puff.velocity = {puff.velocity.x * 0.9f, puff.velocity.y * 0.97f, puff.velocity.z * 0.9f};
        puff.radius += puff.growth;
        puff.growth *= 0.965f;
    }
    std::erase_if(sparks_, [](const Spark& spark) { return spark.age + 1 >= spark.life; });
    for (Spark& spark : sparks_) {
        ++spark.age;
        spark.velocity.y -= kGravity;
        spark.at = spark.at + spark.velocity;
        if (spark.at.y < spark.floor && spark.velocity.y < 0.0f) {
            spark.at.y = spark.floor;
            spark.velocity = {spark.velocity.x * 0.7f, spark.velocity.y * -0.45f, spark.velocity.z * 0.7f};
        }
    }
    for (int number = 0; number < kCars; ++number) {
        const Car& car = cars[std::size_t(number)];
        if (!car.present) {
            flames_[std::size_t(number)] = {};
            trails_[std::size_t(number)] = {};
        } else {
            burn(number, car);
            for (int wheel = 0; wheel < 4; ++wheel) {
                mark(number, car, wheel, wet);
                smoke(car, wheel, wet);
            }
        }
        last_[std::size_t(number)] = car;
    }
    for (const Touch& touch : touches) spark(touch);
}

void puff_mesh(const Effects& effects, const View& view, std::size_t limit, Mesh& mesh) {
    mesh.clear();
    static thread_local std::vector<std::pair<float, const Puff*>> seen;
    seen.clear();
    for (const Puff& puff : effects.puffs())
        if (const float away = depth(view, puff.at + puff.velocity * view.ahead, 7000.0f); away >= 0.0f) seen.push_back({away, &puff});
    std::sort(seen.begin(), seen.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second > b.second; });
    const std::size_t skip = seen.size() > limit ? seen.size() - limit : 0; // the farthest
    const Point right{view.forward_z, 0, -view.forward_x}, up{0, 1, 0};
    for (std::size_t i = skip; i < seen.size(); ++i) {
        const Puff& puff = *seen[i].second;
        const float age = std::min((float(puff.age) + view.ahead) / float(puff.life), 1.0f), size = puff.radius + puff.growth * view.ahead;
        const Point place = puff.at + puff.velocity * view.ahead;
        // It appears softly, thins out, and does not fill the picture when the viewer drives into it.
        const float opacity = puff.opacity * std::min((float(puff.age + 1) + view.ahead) / 4.0f, 1.0f) * (1.0f - age) * (1.0f - age * 0.4f) *
            std::clamp((seen[i].first - 100.0f) / 250.0f, 0.0f, 1.0f) * std::clamp((7000.0f - seen[i].first) / 1500.0f, 0.0f, 1.0f);
        if (opacity < 0.004f) continue;
        const float r = float(puff.color >> 24) / 255.0f, g = float(puff.color >> 16 & 255) / 255.0f, b = float(puff.color >> 8 & 255) / 255.0f;
        // Squashed and raised, so that the ground does not cut it, and lit from above.
        add_disc(mesh, place + Point{0, size * 0.55f, 0}, right * size, up * (size * 0.8f), float(puff.life) * 0.7f + age, [&](float radius, float height) {
            const float light = view.light * (0.9f + 0.18f * height);
            return pack(r * light, g * light, b * light, radius == 0.0f ? opacity : radius < 1.0f ? opacity * 0.62f : 0.0f);
        });
    }
}

void spark_mesh(const Effects& effects, const View& view, std::size_t limit, Mesh& mesh) {
    mesh.clear();
    for (auto spark = effects.sparks().rbegin(); spark != effects.sparks().rend() && mesh.shapes.size() < limit; ++spark) {
        const Point at = spark->at + spark->velocity * view.ahead;
        const float away = depth(view, at, 5000.0f);
        if (away < 0.0f) continue;
        const float speed = length(spark->velocity);
        const Point along = speed > 0.01f ? spark->velocity * (1.0f / speed) : Point{0, 1, 0};
        // Across the streak as the viewer sees it. Far streaks keep a visible width.
        const Point look{view.forward_x, 0, view.forward_z};
        Point side{along.y * look.z - along.z * look.y, along.z * look.x - along.x * look.z, along.x * look.y - along.y * look.x};
        const float across = length(side);
        side = across > 0.05f ? side * (1.0f / across) : Point{view.forward_z, 0, -view.forward_x};
        const float width = std::max(1.5f, away * 0.0022f), age = std::min((float(spark->age) + view.ahead) / float(spark->life), 1.0f);
        const Point tail = at - along * std::clamp(speed * 1.1f, 6.0f, 90.0f), middle = at - along * width;
        const float green = mix(0.92f, 0.35f, age), blue = mix(0.65f, 0.05f, std::min(age * 2.0f, 1.0f)), fade = std::min((1.0f - age) * 2.5f, 1.0f);
        const std::uint32_t hot = pack(1.0f, green, blue, fade), cool = pack(1.0f, green * 0.6f, blue * 0.3f, 0.0f);
        add_shape(mesh, {{at + along * width, hot}, {middle + side * width, hot}, {middle - side * width, hot}, {tail, cool}}, {0, 1, 2, 1, 3, 2});
    }
}

void mark_mesh(const Effects& effects, const View& view, std::size_t limit, Mesh& mesh) {
    mesh.clear();
    const auto& marks = effects.marks();
    for (std::size_t i = 0; i < marks.size() && mesh.shapes.size() < limit; ++i) {
        // Newest first; the oldest part of a full ring fades away.
        const Mark& mark = marks[(effects.next_mark() + kMarks - 1 - i) % kMarks];
        const float away = depth(view, mark.corner[2], 8000.0f);
        if (away < 0.0f) continue;
        const float fade = std::min(float(kMarks - i) / 256.0f, 1.0f) * std::clamp((8000.0f - away) / 2000.0f, 0.0f, 1.0f);
        const auto opacity = std::uint32_t(mark.opacity * fade * 255.0f) & ~3u; // few steps, so that neighbours share a draw
        if (opacity == 0) continue;
        add_shape(mesh, {{mark.corner[0], 0x010101FFu}, {mark.corner[1], 0x010101FFu}, {mark.corner[2], 0x010101FFu}, {mark.corner[3], 0x010101FFu}}, {0, 1, 2, 1, 3, 2}, opacity);
    }
}

void flame_mesh(const Flame& flame, const Exhaust& exhaust, Mesh& mesh) {
    mesh.clear();
    if (flame.left <= 0) return;
    const float life = float(flame.left) / float(kFlameUpdates); // 1 down to nearly 0
    std::uint32_t seed = flame.seed + std::uint32_t(flame.left) * 7919u;
    const auto random = [&] { seed = lambo::rain::hash(seed + 1u); return float(seed & 0xFFFFu) / 65535.0f; };
    for (float side : {-1.0f, 1.0f}) {
        const Point pipe{exhaust.x * side, exhaust.y, exhaust.z};
        const float size = flame.strength * (0.55f + 0.45f * life) * (0.8f + 0.4f * random()), reach = 62.0f * size;
        // Seen from the side: two crossed tongues.
        const std::uint32_t root = pack(0.75f, 0.85f, 1.0f, 0.85f * life + 0.1f), body = pack(1.0f, 0.62f, 0.12f, 0.8f * life), tip = pack(1.0f, 0.25f, 0.02f, 0.0f);
        const float wide = 11.0f * size;
        for (const Point across : {Point{wide, 0, 0}, Point{0, wide, 0}}) {
            const Point middle = pipe + Point{0, 0, -reach * 0.35f};
            add_shape(mesh, {{pipe, root}, {middle + across, body}, {middle - across, body}, {pipe + Point{0, 0, -reach}, tip}}, {0, 1, 2, 1, 3, 2});
        }
        // Seen from behind: a glow, the fire and its hot middle, from the pipe outwards.
        struct Layer { float distance, radius, r, g, b, a; };
        for (const Layer& layer : {Layer{3, 34, 1.0f, 0.3f, 0.04f, 0.45f}, Layer{14, 19, 1.0f, 0.62f, 0.12f, 0.85f}, Layer{20, 9, 1.0f, 0.95f, 0.75f, 1.0f}}) {
            const float radius = layer.radius * size * (0.85f + 0.3f * random());
            add_disc(mesh, pipe + Point{0, 0, -layer.distance * size - 1.0f}, {radius, 0, 0}, {0, radius, 0}, random() * kPi, [&](float at, float) {
                const float a = layer.a * (0.3f + 0.7f * life);
                return pack(layer.r, layer.g, layer.b, at == 0.0f ? a : at < 1.0f ? a * 0.7f : 0.0f);
            });
        }
    }
}

} // namespace lambo::vfx
