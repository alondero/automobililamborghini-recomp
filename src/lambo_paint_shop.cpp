#include "lambo_paint_shop.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <span>
#include <utility>

#include "json/json.hpp"
#include "lambo_car_card.h"

namespace lambo::paint_shop {
namespace {

constexpr int kVersion = 1, kStep = 8;  // the pictures have 32 steps of each colour
// The game's order of the cars. tests/test_car_card_rom.py.
constexpr std::array kOrder{0, 4, 1, 2, 3, 5, 6, 7};
constexpr std::array kFinishes{"GLOSS", "METALLIC", "PEARL", "MATTE"};
constexpr std::array kWheelNames{"THE GAME'S", "SILVER", "WHITE", "BLACK", "GOLD", "BRONZE", "RED"};
static_assert(kFinishes.size() == std::size_t(Finish::Count) && kWheelNames.size() == std::size_t(Wheels::Count));
struct Named { const char* name; Rgb color; };
constexpr std::array kColors{
    Named{"YELLOW", {255, 200, 0}}, Named{"AMBER", {248, 144, 0}}, Named{"ORANGE", {240, 88, 0}}, Named{"RED", {208, 16, 8}},
    Named{"BURGUNDY", {104, 8, 24}}, Named{"PINK", {248, 80, 160}}, Named{"PURPLE", {96, 16, 176}}, Named{"NAVY", {8, 24, 96}},
    Named{"BLUE", {24, 104, 248}}, Named{"TURQUOISE", {0, 168, 184}}, Named{"GREEN", {0, 88, 40}}, Named{"LIME", {128, 216, 16}},
    Named{"WHITE", {240, 240, 240}}, Named{"SILVER", {168, 176, 184}}, Named{"GREY", {80, 88, 96}}, Named{"BLACK", {24, 24, 32}}};

int turn(int value, int direction, int count) { return (value + direction + count) % count; }

float light(Rgb c) { return (0.299f * c.r + 0.587f * c.g + 0.114f * c.b) / 255.0f; }
int brightest(Rgb c) { return std::max({c.r, c.g, c.b}); }
int apart(Rgb a, Rgb b) { return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)}); }

struct Hue { float angle = 0, strength = 0, value = 0; };
Hue hue_of(Rgb c) {
    const float high = float(brightest(c)), span = high - float(std::min({c.r, c.g, c.b}));
    if (span == 0) return {0, 0, high / 255};
    const float sixth = high == c.r ? std::fmod((c.g - c.b) / span + 6, 6.0f) : high == c.g ? (c.b - c.r) / span + 2 : (c.r - c.g) / span + 4;
    return {sixth * 60, span / high, high / 255};
}

// Whether this is the bodywork's colour in some light.
bool is_shade(Rgb color, Rgb body) {
    const Hue a = hue_of(color), b = hue_of(body);
    if (a.value < 0.06f) return true;
    // With 5 bits for each colour, the hue of a dark one is uncertain.
    const float doubt = 9.0f / float(std::max(1, brightest(color)));
    if (b.strength < 0.25f) return a.strength < b.strength + 0.14f + doubt;
    const float turned = std::fabs(std::fmod(a.angle - b.angle + 540, 360.0f) - 180);
    return turned <= 13 + 60 * doubt && (a.strength > 0.45f * b.strength - doubt || (a.value > b.value && a.strength > 0.12f && turned <= 20));
}

// The new colour in the light that the old one shows: darker, or on the way to white.
Rgb in_light(Rgb was, Rgb body, Rgb color) {
    const float l = light(was), full = std::max(light(body), 0.02f);
    const float dark = std::min(l / full, 1.0f), white = l > full ? 0.8f * (l - full) / std::max(1 - full, 0.01f) : 0.0f;
    const auto part = [&](int c) { return std::uint8_t(std::lround(std::clamp(float(c) * dark + (255 - float(c) * dark) * white, 0.0f, 255.0f))); };
    return {part(color.r), part(color.g), part(color.b)};
}

std::uint16_t stored(Rgb c, unsigned alpha) {
    const auto five = [](int value) { return unsigned(std::lround(float(value) * 31 / 255)); };
    return std::uint16_t(five(c.r) << 11 | five(c.g) << 6 | five(c.b) << 1 | alpha);
}

// A picture from any number of colours. The nearest ones join until 16 are left.
Picture picture_of(int width, int height, const std::vector<std::uint16_t>& pixels) {
    std::map<std::uint16_t, int> counts;
    for (const std::uint16_t pixel : pixels) ++counts[pixel];
    std::vector<std::pair<std::uint16_t, int>> colors(counts.begin(), counts.end());
    std::map<std::uint16_t, std::uint16_t> joined;
    while (colors.size() > 16) {
        float least = 1e30f;
        std::size_t keep = 0, drop = 1;
        for (std::size_t i = 0; i < colors.size(); ++i)
            for (std::size_t j = i + 1; j < colors.size(); ++j) {
                const float far = float(apart(rgb_of(colors[i].first), rgb_of(colors[j].first))) + ((colors[i].first ^ colors[j].first) & 1 ? 1000.0f : 0.0f);
                const float cost = far * far * float(std::min(colors[i].second, colors[j].second));
                if (cost < least) { least = cost; keep = i; drop = j; }
            }
        if (colors[keep].second < colors[drop].second) std::swap(keep, drop);
        joined[colors[drop].first] = colors[keep].first;
        colors[keep].second += colors[drop].second;
        colors.erase(colors.begin() + std::ptrdiff_t(drop));
    }
    Picture result{width, height, {}, {}};
    std::map<std::uint16_t, std::uint8_t> index;
    for (const auto& [color, count] : colors) {
        result.palette[index.size()] = color;
        index.emplace(color, std::uint8_t(index.size()));
    }
    for (std::uint16_t pixel : pixels) {
        for (auto next = joined.find(pixel); next != joined.end(); next = joined.find(pixel)) pixel = next->second;
        result.texels.push_back(index.at(pixel));
    }
    return result;
}

} // namespace

Rgb rgb_of(std::uint16_t color) {
    const auto eight = [&](int shift) { return std::uint8_t(std::lround(float(color >> shift & 31) * 255 / 31)); };
    return {eight(11), eight(6), eight(1)};
}

Rgb body_color(const std::vector<Picture>& pictures) {
    std::map<std::uint16_t, int> counts;
    int all = 0;
    for (const Picture& picture : pictures)
        for (const std::uint8_t texel : picture.texels) ++counts[picture.palette[texel & 15]], ++all;
    constexpr int kDark = 40;
    Rgb best;
    float most = -1;
    for (const auto& [color, count] : counts) {
        const Rgb body = rgb_of(color);
        if (brightest(body) < kDark) continue;
        float score = 0;
        for (const auto& [other, many] : counts)
            if (brightest(rgb_of(other)) >= kDark && is_shade(rgb_of(other), body)) score += float(many);
        if (hue_of(body).strength < 0.25f) score *= 0.55f; // every car has grey glass, tires and grilles
        score *= 1 + float(count) / float(all);
        if (score > most) { most = score; best = body; }
    }
    int common = -1;
    const Rgb family = best;
    for (const auto& [color, count] : counts)
        if (const Rgb one = rgb_of(color); brightest(one) >= kDark && is_shade(one, family) && count > common) { common = count; best = one; }
    return best;
}

Picture repaint(const Paint& original, const std::array<Paint, 2>& others, Rgb color) {
    const Picture& from = *original.picture;
    std::vector<std::uint16_t> pixels;
    pixels.reserve(from.texels.size());
    for (std::size_t i = 0; i < from.texels.size(); ++i) {
        const std::uint16_t old = from.palette[from.texels[i] & 15];
        const Rgb was = rgb_of(old);
        const int near = std::min(48, brightest(was) * 2 / 5);
        const bool in_all = brightest(was) > 60 && std::ranges::all_of(others, [&](const Paint& other) {
            return other.picture && other.picture->texels.size() == from.texels.size() &&
                apart(was, rgb_of(other.picture->palette[other.picture->texels[i] & 15])) < near;
        });
        pixels.push_back(in_all || !is_shade(was, original.body) ? old : stored(in_light(was, original.body, color), old & 1));
    }
    return picture_of(from.width, from.height, pixels);
}

Picture repaint_wheel(const Picture& wheel, Wheels wheels) {
    static constexpr std::array<Rgb, std::size_t(Wheels::Count)> kMetals{Rgb{}, Rgb{208, 212, 220}, Rgb{250, 250, 250}, Rgb{20, 20, 24},
        Rgb{230, 180, 60}, Rgb{164, 104, 56}, Rgb{200, 24, 16}};
    if (wheels == Wheels::Original) return wheel;
    Picture result = wheel;
    // The rim is the brighter metal. The tire is almost black and stays.
    std::array<int, 16> counts{};
    for (const std::uint8_t texel : wheel.texels) ++counts[texel & 15];
    Rgb metal;
    int most = 0;
    for (std::size_t i = 0; i < 16; ++i)
        if (const Rgb one = rgb_of(wheel.palette[i]); brightest(one) >= 110 && counts[i] > most) { most = counts[i]; metal = one; }
    if (!most) return wheel;
    for (std::uint16_t& entry : result.palette)
        if (const Rgb was = rgb_of(entry); brightest(was) >= 64) entry = stored(in_light(was, metal, kMetals[std::size_t(wheels)]), entry & 1);
    return result;
}

Shine shine_of(const Coat& coat) {
    if (!coat.own) return {};
    const auto linear = [](std::uint8_t c) { const float part = float(c) / 255; return part * part; };
    const std::array<float, 3> color{linear(coat.color.r), linear(coat.color.g), linear(coat.color.b)};
    Shine shine;
    switch (coat.finish) {
    case Finish::Metallic:
        for (std::size_t c = 0; c < 3; ++c) shine.flakes[c] = 0.03f + 0.20f * color[c];
        break;
    case Finish::Pearl:         // another colour where the light falls on it
        shine.flakes = {0.04f + 0.16f * color[2], 0.04f + 0.16f * color[0], 0.04f + 0.16f * color[1]};
        break;
    case Finish::Matte: shine.gloss = 0.12f; break;
    default: break;
    }
    return shine;
}

std::string Garage::write() const {
    auto list = nlohmann::json::object();
    for (int car = 0; car < kCars; ++car) {
        const Coat& coat = cars[std::size_t(car)];
        list[std::to_string(car)] = {{"own", coat.own}, {"color", {coat.color.r, coat.color.g, coat.color.b}},
            {"finish", kFinishes[std::size_t(coat.finish)]}, {"wheels", kWheelNames[std::size_t(coat.wheels)]}};
    }
    return nlohmann::json{{"version", kVersion}, {"cars", list}}.dump(2);
}

std::optional<Garage> Garage::read(const std::string& text) {
    const auto document = nlohmann::json::parse(text, nullptr, false);
    if (!document.is_object() || document.value("version", nlohmann::json()) != kVersion) return {};
    const auto list = document.find("cars");
    if (list == document.end() || !list->is_object()) return {};
    Garage result;
    for (int car = 0; car < kCars; ++car) {
        const auto item = list->find(std::to_string(car));
        if (item == list->end() || !item->is_object()) continue;
        Coat& coat = result.cars[std::size_t(car)];
        if (const auto own = item->find("own"); own != item->end() && own->is_boolean()) coat.own = own->get<bool>();
        if (const auto color = item->find("color"); color != item->end() && color->is_array() && color->size() == 3) {
            const std::array parts{&coat.color.r, &coat.color.g, &coat.color.b};
            for (std::size_t c = 0; c < 3; ++c)
                if ((*color)[c].is_number()) *parts[c] = std::uint8_t(std::clamp((*color)[c].get<double>(), 0.0, 255.0));
        }
        const auto name = [&](const char* field, std::span<const char* const> names, int fallback) {
            const auto value = item->find(field);
            if (value == item->end() || !value->is_string()) return fallback;
            const auto found = std::ranges::find(names, value->get<std::string>());
            return found == names.end() ? fallback : int(found - names.begin());
        };
        coat.finish = Finish(name("finish", kFinishes, 0));
        coat.wheels = Wheels(name("wheels", kWheelNames, 0));
    }
    return result;
}

const char* title(Row row) {
    constexpr std::array names{"CAR", "PAINT", "COLOUR", "RED", "GREEN", "BLUE", "FINISH", "WHEELS"};
    static_assert(names.size() == std::size_t(kRows));
    return names[std::size_t(row)];
}

void Editor::step(Row row, int direction) {
    if (!usable(row)) return;
    Coat& coat = garage_.cars[std::size_t(car_)];
    const auto shade = [&](std::uint8_t& part) {
        // 0 to 248 in steps, and the full 255.
        const int level = std::clamp((part + (part == 255 ? 1 : 0)) / kStep + direction, 0, 256 / kStep);
        part = std::uint8_t(std::min(level * kStep, 255));
    };
    switch (row) {
    case Row::Car: {
        const int at = int(std::ranges::find(kOrder, car_) - kOrder.begin());
        car_ = kOrder[std::size_t(turn(at, direction, kCars))];
        break;
    }
    case Row::Paint: coat.own = !coat.own; break;
    case Row::Color: {
        const auto found = std::ranges::find(kColors, coat.color, &Named::color);
        const int at = found == kColors.end() ? (direction > 0 ? -1 : 0) : int(found - kColors.begin());
        coat.color = kColors[std::size_t(turn(at, direction, int(kColors.size())))].color;
        break;
    }
    case Row::Red: shade(coat.color.r); break;
    case Row::Green: shade(coat.color.g); break;
    case Row::Blue: shade(coat.color.b); break;
    case Row::Finish: coat.finish = Finish(turn(int(coat.finish), direction, int(Finish::Count))); break;
    case Row::Wheels: coat.wheels = Wheels(turn(int(coat.wheels), direction, int(Wheels::Count))); break;
    case Row::Count: break;
    }
}

std::string Editor::value(Row row) const {
    const auto percent = [](std::uint8_t part) { return std::to_string(std::lround(float(part) * 100 / 255)) + "%"; };
    const Coat& now = coat();
    switch (row) {
    case Row::Car: {
        const auto* stats = lambo::car_card::stats_for_category(car_);
        return stats ? stats->name : "";
    }
    case Row::Paint: return now.own ? "YOUR OWN" : "THE GAME'S";
    case Row::Color: {
        const auto found = std::ranges::find(kColors, now.color, &Named::color);
        return found == kColors.end() ? "MIXED" : found->name;
    }
    case Row::Red: return percent(now.color.r);
    case Row::Green: return percent(now.color.g);
    case Row::Blue: return percent(now.color.b);
    case Row::Finish: return kFinishes[std::size_t(now.finish)];
    case Row::Wheels: return kWheelNames[std::size_t(now.wheels)];
    case Row::Count: break;
    }
    return "";
}

} // namespace lambo::paint_shop
