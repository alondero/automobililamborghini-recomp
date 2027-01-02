#pragma once
// Paint of the player's own for each car: colour, finish and wheels. The game draws a car
// from pictures of 16 colours, and every car has three sets of them. This makes new pictures
// from one of those sets; the game's data stays as it is. docs/paint-shop.md
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct LamboVehicleRecord;

namespace lambo::paint_shop {

constexpr int kCars = 8;        // by category, as in lambo_car_card.h
enum class Finish { Gloss, Metallic, Pearl, Matte, Count };
enum class Wheels { Original, Silver, White, Black, Gold, Bronze, Red, Count };

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};

struct Coat {
    bool own = false;           // off: the game's paint
    Rgb color{30, 110, 255};
    Finish finish = Finish::Gloss;
    Wheels wheels = Wheels::Original;
    bool operator==(const Coat&) const = default;
};

struct Garage {
    std::array<Coat, kCars> cars;
    std::string write() const;
    // A value that is not there or out of range keeps its default. Nothing for a text that
    // is not a garage.
    static std::optional<Garage> read(const std::string& text);
    bool operator==(const Garage&) const = default;
};

// The page that edits it.
enum class Row { Car, Paint, Color, Red, Green, Blue, Finish, Wheels, Count };
constexpr int kRows = int(Row::Count);
const char* title(Row row);
class Editor {
public:
    explicit Editor(Garage garage = {}, int car = 0) : garage_(garage), car_(car) {}
    void step(Row row, int direction);
    std::string value(Row row) const;
    bool usable(Row row) const { return row <= Row::Paint || coat().own; }
    const Garage& garage() const { return garage_; }
    int car() const { return car_; }        // a category
    const Coat& coat() const { return garage_.cars[std::size_t(car_)]; }
private:
    Garage garage_;
    int car_ = 0;
};

// A picture of 16 colours, as the console stores them: RGBA with 5, 5, 5 and 1 bits.
struct Picture {
    int width = 0, height = 0;
    std::array<std::uint16_t, 16> palette{};
    std::vector<std::uint8_t> texels; // an index each
    bool operator==(const Picture&) const = default;
};
Rgb rgb_of(std::uint16_t color);
// The colour of the bodywork: the one with the most shades in these pictures of one car.
Rgb body_color(const std::vector<Picture>& pictures);
// The same picture with other bodywork. What the picture shows in all three paints of the
// car, such as lamps and wheels, stays. Those are the other two paints.
struct Paint { const Picture* picture; Rgb body; };
Picture repaint(const Paint& original, const std::array<Paint, 2>& others, Rgb color);
// The same wheel with another metal.
Picture repaint_wheel(const Picture& wheel, Wheels wheels);

// What the finish adds to the light of docs/car-reflections.md.
struct Shine {
    std::array<float, 3> flakes{}; // coloured light from metal in the paint
    float gloss = 1.0f;            // share of the clear coat's mirror
};
Shine shine_of(const Coat& coat);

// The player's garage, kept in garage.json. Any thread.
Garage garage();
void set_garage(const Garage& garage);
// Game thread: how this object shines, and the work of each update.
Shine shine(std::uint8_t* rdram, int object);
void tick(std::uint8_t* rdram);
void forget();                  // for the tests
} // namespace lambo::paint_shop
