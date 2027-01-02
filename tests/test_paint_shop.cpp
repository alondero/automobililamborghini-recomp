// Paint of the player's own: src/lambo_paint_shop*.cpp. A small car is made in a memory
// image, so that no cartridge is needed. docs/paint-shop.md
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_paint_shop.h"
#include "lambo_race_field.h"
#include "lambo_vehicle.h"
#include "../guest/car_paint.h"

using namespace lambo::paint_shop;

namespace {
int failures = 0;
void check(bool condition, const std::string& message) {
    if (!condition) { std::fprintf(stderr, "FAIL %s\n", message.c_str()); ++failures; }
}
std::filesystem::path folder;
std::string read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
constexpr std::uint16_t color16(int r, int g, int b) { return std::uint16_t(r << 11 | g << 6 | b << 1 | 1); }
int apart(Rgb a, Rgb b) { return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)}); }

// Four rows: body, body in the shade, a red lamp, and a grey wheel.
constexpr int kWidth = 64, kHeight = 32;
enum Spot { Body, Shade, Lamp, Wheel };
Picture picture(std::uint16_t body, std::uint16_t shade) {
    Picture made{kWidth, kHeight, {body, shade, color16(28, 2, 2), color16(18, 18, 18)}, {}};
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) made.texels.push_back(std::uint8_t(y < 16 ? Body : y < 24 ? Shade : x < 32 ? Lamp : Wheel));
    return made;
}
Rgb seen(const Picture& from, Spot spot) {
    const int y = spot == Body ? 4 : spot == Shade ? 20 : 28, x = spot == Wheel ? 40 : 4;
    return rgb_of(from.palette[from.texels[std::size_t(y * kWidth + x)]]);
}
constexpr std::array<std::uint16_t, 3> kBodies{color16(29, 24, 0), color16(3, 5, 28), color16(27, 27, 27)};
constexpr std::array<std::uint16_t, 3> kShades{color16(15, 12, 0), color16(1, 2, 14), color16(14, 14, 14)};
}

namespace lambo::config {
std::filesystem::path app_config_dir() { return folder; }
bool car_select_info() { return false; }
}

static void colors() {
    std::array<Picture, 3> paints;
    std::array<Rgb, 3> bodies;
    for (std::size_t i = 0; i < 3; ++i) {
        paints[i] = picture(kBodies[i], kShades[i]);
        bodies[i] = body_color({paints[i]});
        check(bodies[i] == rgb_of(kBodies[i]), "the body is the colour with most of the picture");
    }
    constexpr Rgb green{0, 200, 64};
    for (std::size_t i = 0; i < 3; ++i) {
        const Picture before = paints[i];
        const Picture now = repaint({&paints[i], bodies[i]}, {Paint{&paints[(i + 1) % 3], bodies[(i + 1) % 3]}, Paint{&paints[(i + 2) % 3], bodies[(i + 2) % 3]}}, green);
        check(paints[i] == before, "the picture that was painted from stays");
        check(now.width == kWidth && now.height == kHeight && now.texels.size() == before.texels.size(), "the same size");
        check(apart(seen(now, Body), green) <= 8, "the body has the new colour");
        check(apart(seen(now, Shade), {0, 100, 32}) <= 24, "and about half of it in the shade: " + std::to_string(seen(now, Shade).g));
        check(seen(now, Lamp) == seen(before, Lamp), "a lamp keeps its colour");
        check(seen(now, Wheel) == seen(before, Wheel), "a wheel keeps its colour, also on a grey car");
    }
    // A red car with the same red in its lamps, which the other paints tell apart.
    const Picture red = picture(color16(28, 2, 2), color16(14, 1, 1));
    const Picture now = repaint({&red, body_color({red})}, {Paint{&paints[0], bodies[0]}, Paint{&paints[1], bodies[1]}}, green);
    check(apart(seen(now, Body), green) <= 8 && seen(now, Lamp) == seen(red, Lamp), "a red lamp on a red car");

    // More colours than a picture can hold: bright and dark halves of 16 shades each.
    Picture many{kWidth, kHeight, {}, {}};
    for (int i = 0; i < 16; ++i) many.palette[std::size_t(i)] = i < 8 ? color16(3 * i + 4, 0, 0) : color16(i, i, i);
    for (int i = 0; i < kWidth * kHeight; ++i) many.texels.push_back(std::uint8_t(i % 16));
    const Picture mixed = repaint({&many, rgb_of(many.palette[7])}, {Paint{nullptr, {}}, Paint{nullptr, {}}}, green);
    check(std::set<std::uint8_t>(mixed.texels.begin(), mixed.texels.end()).size() <= 16, "sixteen colours at most");

    const Picture wheel = [] {
        Picture made{8, 8, {color16(2, 2, 2), color16(22, 22, 22), color16(12, 12, 12)}, {}};
        for (int i = 0; i < 64; ++i) made.texels.push_back(std::uint8_t(i % 3));
        return made;
    }();
    check(repaint_wheel(wheel, Wheels::Original) == wheel, "the game's wheels");
    const Picture gold = repaint_wheel(wheel, Wheels::Gold);
    check(gold.palette[0] == wheel.palette[0], "the tire stays black");
    check(apart(rgb_of(gold.palette[1]), {230, 180, 60}) <= 8 && rgb_of(gold.palette[2]).r < 180, "a gold rim with its shade");
}

static void finishes() {
    Coat coat;
    coat.finish = Finish::Metallic;
    check(shine_of(coat).flakes[0] == 0 && shine_of(coat).gloss == 1, "no finish on the game's paint");
    coat.own = true;
    coat.color = {255, 0, 0};
    const Shine metallic = shine_of(coat);
    check(metallic.flakes[0] > metallic.flakes[1] && metallic.gloss == 1, "flakes have the colour of the paint");
    coat.finish = Finish::Matte;
    check(shine_of(coat).gloss < 0.5f && shine_of(coat).flakes[0] == 0, "matte paint hardly mirrors");
    for (int finish = 0; finish < int(Finish::Count); ++finish)
        for (const Rgb color : {Rgb{0, 0, 0}, Rgb{255, 255, 255}}) {
            coat.finish = Finish(finish);
            coat.color = color;
            for (const float flake : shine_of(coat).flakes) check(flake >= 0 && flake <= 1, "flakes mirror no more light than there is");
        }
}

static void garage_file() {
    forget();
    Garage one;
    one.cars[3] = {true, {1, 2, 255}, Finish::Pearl, Wheels::Bronze};
    check(Garage::read(one.write()) == one, "a garage is read as it was written");
    for (const char* text : {"", "{", "[]", "{\"version\":9,\"cars\":{}}", "{\"version\":1,\"cars\":3}"})
        check(!Garage::read(text), std::string("no garage: ") + text);
    const auto odd = Garage::read(R"({"version":1,"cars":{"0":{"own":true,"color":[-5,300,12.5],"finish":"SHINY","wheels":7},"1":5,"2":{"own":1,"color":[1,2]},"9":{}}})");
    check(odd && odd->cars[0] == Coat{true, {0, 255, 12}, Finish::Gloss, Wheels::Original}, "colours are limited and unknown names keep the default");
    check(odd && odd->cars[1] == Coat{} && odd->cars[2] == Coat{}, "nonsense keeps the default");

    set_garage(one);
    check(Garage::read(read(folder / "garage.json")) == one, "the garage is in its file");
    forget();
    check(garage() == one, "and comes back with the next start");

    Editor editor(Garage{}, 0);
    check(!editor.usable(Row::Color) && editor.usable(Row::Car), "a colour needs paint of your own");
    editor.step(Row::Color, 1);
    check(editor.coat() == Coat{}, "a row that is not usable does nothing");
    editor.step(Row::Paint, 1);
    for (const Row row : {Row::Red, Row::Green, Row::Blue}) {
        for (int i = 0; i < 40; ++i) editor.step(row, 1);
        check(editor.value(row) == "100%", "the most of a colour");
        for (int i = 0; i < 40; ++i) editor.step(row, -1);
        check(editor.value(row) == "0%", "none of it");
        editor.step(row, 1);
        editor.step(row, -1);
        check(editor.value(row) == "0%", "a step back is the same step");
    }
    check(editor.value(Row::Color) == "MIXED", "a colour without a name");
    std::set<std::string> names;
    for (int i = 0; i < 40; ++i) { editor.step(Row::Color, 1); names.insert(editor.value(Row::Color)); }
    check(names.size() == 16 && !names.contains("MIXED"), "sixteen named colours");
    std::set<std::string> cars;
    for (int i = 0; i < 8; ++i) { editor.step(Row::Car, 1); cars.insert(editor.value(Row::Car)); }
    check(cars.size() == 8 && editor.car() == 0, "eight cars in a circle");
}

// The guest's memory: models 0 to 2 are one car in three paints.
struct Memory {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0xA40000);
    std::uint8_t* rdram = bytes.data();
    static constexpr std::uint32_t kModels = 0x8013D490u, kCarData = 0x80200000u, kWheelData = 0x80300000u, kArea = 0x80940000u;
    std::uint32_t next = kCarData;
    gpr at(std::uint32_t address) const { return gpr(std::int32_t(address)); }
    void word(std::uint32_t address, std::uint32_t value) { MEM_W(0, at(address)) = std::int32_t(value); }
    std::uint32_t word(std::uint32_t address) { return std::uint32_t(MEM_W(0, at(address))); }
    void half(std::uint32_t address, int value) { MEM_H(0, at(address)) = std::int16_t(value); }
    std::uint32_t take(std::uint32_t size) { const std::uint32_t start = next; next += (size + 15) & ~15u; return start; }
    std::uint32_t list(const std::vector<std::array<std::uint32_t, 2>>& commands) {
        const std::uint32_t start = take(std::uint32_t(commands.size()) * 8);
        for (std::uint32_t i = 0; i < commands.size(); ++i) { word(start + i * 8, commands[i][0]); word(start + i * 8 + 4, commands[i][1]); }
        return start;
    }
    std::uint32_t list_of(const Picture& shown, std::uint32_t mesh) {
        const std::uint32_t palette = take(32), texels = take(std::uint32_t(shown.texels.size()) / 2);
        for (int i = 0; i < 16; ++i) half(palette + std::uint32_t(i) * 2, shown.palette[std::size_t(i)]);
        for (std::size_t i = 0; i < shown.texels.size(); i += 2) MEM_B(0, at(texels + std::uint32_t(i / 2))) = std::int8_t(shown.texels[i] << 4 | shown.texels[i + 1]);
        return list({{0xB6000000u, 0x20000u}, {0xFD100000u, palette}, {0xF0000000u, 0x0703C000u}, {0xFD500000u, texels}, {0xF3000000u, 0x073FF200u},
            {0xF2000000u, std::uint32_t((shown.width - 1) * 4) << 12 | std::uint32_t((shown.height - 1) * 4)}, {0x06000000u, mesh}, {0xB8000000u, 0}});
    }
    std::uint32_t detail(std::uint32_t near, std::uint32_t far) {
        const std::uint32_t start = take(0x40);
        half(start, 10);
        for (std::uint32_t level = 0; level < 6; ++level) word(start + 0x10 + level * 4, level < 2 ? near : far);
        return start;
    }
    Memory() {
        const std::uint32_t mesh = list({{0xBF000000u, 0x204u}, {0xB8000000u, 0}}), plain = list({{0xE7000000u, 0}, {0xB8000000u, 0}});
        Picture rim{kWidth, kHeight, {color16(1, 1, 1), color16(22, 22, 22)}, {}};
        for (int i = 0; i < kWidth * kHeight; ++i) rim.texels.push_back(std::uint8_t(i % 2));
        const std::uint32_t wheel = detail(list({{0xB6000000u, 0x20000u}, {0x06000000u, list_of(rim, mesh)}, {0xB8000000u, 0}}), plain);
        const std::uint32_t body = take(5 * 0x20);
        for (std::uint32_t part = 0; part < 5; ++part) word(body + part * 0x20 + 4, part < 4 ? wheel : plain);
        for (std::uint32_t model = 0; model < 24; ++model) {
            const Picture shown = picture(kBodies[model % 3], kShades[model % 3]);
            const std::uint32_t record = kModels + model * 0x18;
            half(record, int(model / 3));
            word(record + 4, detail(list_of(shown, mesh), plain));
            word(record + 8, body);
            word(record + 16, list_of(shown, mesh));
        }
        half(LAMBO_GUEST_RACE_MODE_ADDR, 2);
        half(LAMBO_GUEST_PLAYER_COUNT_ADDR, 1);
        half(LAMBO_GUEST_GAME_STATE_ADDR, 8);
    }
    std::uint32_t ask(int player, int model, int part) {
        recomp_context ctx{};
        ctx.r4 = player, ctx.r5 = model, ctx.r6 = part;
        lambo_car_paint(rdram, &ctx);
        return std::uint32_t(ctx.r2);
    }
    // The body's colour in the picture that a list loads.
    Rgb body_in(std::uint32_t list) {
        std::uint32_t palette = 0, texels = 0;
        for (; word(list) != 0xB8000000u; list += 8) {
            if (word(list) == 0xFD100000u) palette = word(list + 4);
            if (word(list) == 0xFD500000u) texels = word(list + 4);
        }
        return rgb_of(std::uint16_t(MEM_HU((MEM_BU(4 * kWidth / 2, at(texels)) >> 4) * 2, at(palette))));
    }
};

static void guest_memory() {
    constexpr int kModel = 4;       // the second paint of the car of category 1
    forget();
    set_garage({});
    Memory game;
    const auto shipped = game.bytes;
    for (int part = 0; part < 3; ++part) check(game.ask(0, kModel, part) == 0, "the game's paint is the game's car");
    check(game.bytes == shipped, "and nothing is written");

    Garage garage;
    garage.cars[1] = {true, {0, 200, 64}, Finish::Metallic, Wheels::Gold};
    set_garage(garage);
    for (int part = 0; part < 3; ++part) check(game.ask(0, 0, part) == 0, "another car keeps its paint");
    check(game.ask(-1, kModel, CAR_PAINT_TEXTURE) == 0, "a computer car keeps its paint");
    check(game.ask(4, kModel, 0) == 0 && game.ask(0, 24, 0) == 0 && game.ask(0, -1, 0) == 0, "no fifth player and no other model");

    const std::uint32_t texture = game.ask(0, kModel, CAR_PAINT_TEXTURE), body = game.ask(0, kModel, CAR_PAINT_BODY), menu = game.ask(0, kModel, CAR_PAINT_MENU);
    check(texture >= Memory::kArea && body >= Memory::kArea && menu >= Memory::kArea, "the painted car is in memory of the port");
    check(std::memcmp(game.bytes.data(), shipped.data(), 0x800000) == 0, "the game's own memory does not change");
    check(std::memcmp(game.bytes.data() + 0x900000, shipped.data() + 0x900000, 0x40000) == 0, "nor the race tables");
    const std::uint32_t original = game.word(Memory::kModels + kModel * 0x18 + 4);
    check(apart(game.body_in(game.word(texture + 0x10)), {0, 200, 64}) <= 8, "the near model has the new colour");
    check(apart(game.body_in(menu), {0, 200, 64}) <= 8, "and so has the car of the menu");
    check(game.word(texture) == game.word(original) && game.word(texture + 0x20) == game.word(original + 0x20), "distances, and lists without a picture, are the game's");
    check(game.word(texture + 0x10) == game.word(texture + 0x14), "a list that serves two distances is made once");
    const std::uint32_t wheel = game.word(body + 4);
    check(wheel >= Memory::kArea && game.word(body + 3 * 0x20 + 4) == wheel && game.word(body + 4 * 0x20 + 4) < 0x80800000u, "four new wheels, and the other part stays");
    check(game.word(game.word(wheel + 0x10) + 12) >= Memory::kArea, "a wheel's inner list loads the new metal");

    check(game.ask(0, kModel, CAR_PAINT_TEXTURE) == texture, "the same car is not made again");
    const std::uint32_t second = game.ask(1, kModel, CAR_PAINT_TEXTURE);
    check(second && second != texture, "each player has a car");
    garage.cars[1].color = {255, 0, 0};
    set_garage(garage);
    const std::uint32_t changed = game.ask(0, kModel, CAR_PAINT_TEXTURE);
    check(changed && changed != texture && apart(game.body_in(game.word(texture + 0x10)), {0, 200, 64}) <= 8, "the last car stays while the renderer reads it");

    // A race: the object of the player has the painted car.
    game.half(LAMBO_FIELD_BODIES + 2, 5);
    game.half(LAMBO_GUEST_PLAYER_MODEL_CURSOR_ADDR, kModel);
    const std::uint32_t record = LAMBO_VEHICLE_BASE + 5 * std::uint32_t(sizeof(LamboVehicleRecord));
    game.word(record + offsetof(LamboVehicleRecord, model), changed);
    check(shine(game.rdram, 5).flakes[0] > 0 && shine(game.rdram, 6).flakes[0] == 0 && shine(game.rdram, -1).gloss == 1, "only the painted car has the finish");
    const auto racing = game.bytes;
    tick(game.rdram);
    check(game.bytes == racing, "a car that is there is not touched");
    // A save state has the address of the car but not the car.
    std::fill(game.bytes.begin() + 0x940000, game.bytes.end(), std::uint8_t{});
    tick(game.rdram);
    check(apart(game.body_in(game.word(changed + 0x10)), {255, 0, 0}) <= 8, "a loaded save state gets its car back");

    game.half(LAMBO_GUEST_RACE_MODE_ADDR, 4);
    check(game.ask(0, kModel, CAR_PAINT_TEXTURE) == 0 && game.ask(0, kModel, CAR_PAINT_BODY) == 0, "the demo race stays original");
}

int main() {
    folder = std::filesystem::temp_directory_path() / ("lambo_paint_shop_" + std::to_string(std::rand()) + std::to_string(reinterpret_cast<std::uintptr_t>(&failures) & 0xffff));
    std::filesystem::create_directories(folder);
    colors();
    finishes();
    garage_file();
    guest_memory();
    std::filesystem::remove_all(folder);
    if (failures) std::fprintf(stderr, "%d checks failed\n", failures);
    else std::puts("paint shop ok");
    return failures != 0;
}
