// Guest memory side of the "Modern" effects (docs/modern-effects.md). Game thread only.
// It reads car records, wheel contacts and the camera, and draws through a task-owned
// list that lambo_rain_runtime.cpp splices into the frame. It writes no game record.
#include "lambo_vfx.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "lambo_config.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_native_ticks.h"
#include "lambo_mod_gameplay.h"
#include "lambo_physics.h"
#include "lambo_scene_effects.h"
#include "lambo_vehicle.h"
#include "lambo_replay_viewer.h"
#include "lambo_weather.h"
#include "rt64_extended_gbi.h"

namespace {
using namespace lambo::vfx;

// Guest contract. Owner: the game thread. Names: guest/guest_globals.h, guest/track_effects.h
// and guest/race_records.h; tests/test_vfx.cpp and docs/modern-effects.md.
constexpr std::uint32_t kPauseMenu = 0x800CE808u, kViewport = 0x800CE6A6u;
constexpr std::uint32_t kTirePoints = 0x800BF0E0u;   // three floats for each player's wheel
constexpr std::uint32_t kCameraX = 0x80900600u, kCameraY = 0x80900700u, kCameraZ = 0x80900800u; // floats, by view
constexpr std::uint32_t kForwardZ = 0x80900C00u, kForwardX = 0x80900D00u;
constexpr std::uint32_t kWorldScale = 0x800A2CC0u;   // matrix of one hundredth
constexpr std::uint32_t kSceneMatrices = 0x800A6738u;
constexpr int kSceneMatrixCount = 1024;              // up to 0x800B6738, docs/sky-panorama.md
constexpr int kVehicleMatrix = 0x56;                 // index of the first of the car's four matrices in this view, or -1
constexpr float kRivalReach = 6000;                  // world units
static_assert(kCars == lambo::physics::kLastChannel);
constexpr std::uint32_t kFirstDetail = 0x10;         // of the car's model: its most detailed display list

std::int32_t& word(std::uint8_t* rdram, std::uint32_t a) { return MEM_W(0, static_cast<gpr>(static_cast<std::int32_t>(a))); }
std::int16_t& half(std::uint8_t* rdram, std::uint32_t a) { return MEM_H(0, static_cast<gpr>(static_cast<std::int32_t>(a))); }
float real(std::uint8_t* rdram, std::uint32_t a) {
    float value;
    std::memcpy(&value, &word(rdram, a), sizeof(value));
    return std::isfinite(value) ? value : 0.0f;
}
void store(std::uint8_t* rdram, std::uint32_t target, const std::uint32_t* words, std::size_t count) {
    std::memcpy(&word(rdram, target), words, count * 4);
}

Effects effects;
std::vector<Touch> touches;
std::array<std::uint32_t, kCars> last_update{};
bool active_race = false;
std::array<Exhaust, kCars> exhausts;
std::array<std::uint32_t, kCars> exhaust_model{};

// Off in the title screen's demo, which stays the original game.
bool enabled(std::uint8_t* rdram) {
    return lambo::config::choice(lambo::config::Choice::ModernVfx) != 0 &&
        half(rdram, LAMBO_GUEST_GAME_STATE_ADDR) == 8 && half(rdram, LAMBO_GUEST_RACE_MODE_ADDR) != 4;
}

std::uint32_t car_of(std::uint8_t* rdram, int channel) {
    for (std::uint32_t i = 0; i < LAMBO_VEHICLE_CAPACITY; ++i) {
        const std::uint32_t car = LAMBO_VEHICLE_BASE + i * std::uint32_t(sizeof(LamboVehicleRecord));
        if ((half(rdram, car) & 8) && half(rdram, car + offsetof(LamboVehicleRecord, channel)) == channel) return car;
    }
    return 0;
}
Point point(std::uint8_t* rdram, std::uint32_t a) { return {real(rdram, a), real(rdram, a + 4), real(rdram, a + 8)}; }

// `ground` gives the place of each tire.
template <class Ground>
Car read_car(std::uint8_t* rdram, std::uint32_t record, const LamboVehicleTelemetry& sample, Ground ground) {
    Car car;
    if (!record) return car;
    car.present = true;
    car.velocity = point(rdram, record + offsetof(LamboVehicleRecord, velocity_x));
    car.facing_x = real(rdram, record + offsetof(LamboVehicleRecord, facing_x));
    car.facing_z = real(rdram, record + offsetof(LamboVehicleRecord, facing_z));
    car.speed = float(sample.speed);
    car.engine_speed = sample.engine_speed;
    car.gear = sample.gear;
    car.throttle = sample.throttle;
    car.dark = half(rdram, record + offsetof(LamboVehicleRecord, light)) & 1;
    for (int i = 0; i < 4; ++i) {
        const LamboWheelTelemetry& from = sample.wheel[i];
        car.wheels[std::size_t(i)] = {ground(i),
            from.grounded != 0, from.surface, from.slip, from.spin};
    }
    return car;
}

// The pipes sit near the middle of the tail, just above its lower edge. The model gives its size.
const Exhaust& exhaust_of(std::uint8_t* rdram, int number, std::uint32_t record) {
    const std::uint32_t model = std::uint32_t(word(rdram, record + offsetof(LamboVehicleRecord, model)));
    const auto at = std::size_t(number);
    if (model == exhaust_model[at]) return exhausts[at];
    exhaust_model[at] = model;
    exhausts[at] = {};
    static std::vector<lambo::rain::Triangle> body;
    if (model >= 0x80000000u && model < 0x80800000u - kFirstDetail && (model & 3) == 0 &&
        lambo::rain::road_mesh(rdram, std::uint32_t(word(rdram, model + kFirstDetail)), body) && !body.empty()) {
        Point low = body[0].p[0], high = low;
        for (const auto& triangle : body) for (const Point& p : triangle.p) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        const float width = high.x - low.x, length = high.z - low.z;
        // Anything else is not the body of a car.
        if (width > 100 && width < 400 && length > 250 && length < 800)
            exhausts[at] = {width * 0.15f, low.y + 20, low.z + 4};
    }
    LAMBO_LOG("vfx", "car %d exhaust x=%.0f y=%.0f z=%.0f, %zu triangles\n", number + 1, exhausts[at].x, exhausts[at].y, exhausts[at].z, body.size());
    return exhausts[at];
}

// One update for each new physics sample. A paused race makes none.
void update(std::uint8_t* rdram) {
    std::array<Car, kCars> cars{};
    std::array<Point, kPlayers> places;
    int players = 0;
    bool moved = false;
    for (int player = 0; player < kPlayers; ++player) {
        const auto sample = lambo::physics::latest_sample(player + 1);
        if (!sample) continue;
        const auto at = std::size_t(player);
        if (sample->update != last_update[at]) { last_update[at] = sample->update; moved = true; }
        const std::uint32_t record = car_of(rdram, player + 1);
        cars[at] = read_car(rdram, record, *sample, [&](int i) { return point(rdram, kTirePoints + std::uint32_t(player * 4 + i) * 12); });
        if (record) places[std::size_t(players++)] = point(rdram, record + offsetof(LamboVehicleRecord, position));
    }
    // Computer cars far from every player would only use up the limits.
    for (int channel = lambo::physics::kFirstComputerChannel; channel <= kCars; ++channel) {
        const auto rival = lambo::physics::computer_car(channel);
        const std::uint32_t record = rival ? car_of(rdram, channel) : 0;
        if (!record) continue;
        const Point at = point(rdram, record + offsetof(LamboVehicleRecord, position));
        const bool near = std::any_of(places.begin(), places.begin() + players, [&](Point place) {
            const Point apart = at - place;
            return apart.x * apart.x + apart.z * apart.z < kRivalReach * kRivalReach;
        });
        if (near) cars[std::size_t(channel - 1)] = read_car(rdram, record, rival->sample, [&](int i) {
            return Point{rival->ground[i][0], rival->ground[i][1], rival->ground[i][2]};
        });
    }
    if (!moved || half(rdram, kPauseMenu) != 0) return;
    const bool wet = (lambo_rain_settings(rdram) & 3) != 0;
    effects.step(cars, touches, wet);
    lambo::viewer::record_effects(cars, touches, wet);
    touches.clear();
    static unsigned updates = 0;
    const Counters& total = effects.counters();
    if (++updates % 30 == 0) LAMBO_LOG("vfx", "flames=%llu sparks=%llu smoke_puffs=%llu skid_quads=%llu\n",
        (unsigned long long)total.flames, (unsigned long long)total.sparks,
        (unsigned long long)total.smoke_puffs, (unsigned long long)total.skid_quads);
}

// One list for each view and graphics task, allocated once at the most it can need.
struct Buffer { std::uint32_t address = 0, capacity = 0; };
std::array<std::array<Buffer, kPlayers>, 2> buffers;

constexpr std::uint32_t kFirstSlot = 32, kSlots = 63; // RT64's extended vertex slots
constexpr std::size_t kMostFlames = 8;                // cars with a flame in one view; players come first
constexpr std::size_t kMostFlameShapes = kFlameShapes * kMostFlames;

constexpr std::uint32_t kMatrixBytes = 64;
// A disc has 13 vertices, 18 triangles; the others 4 and 2. Each shape may start a load.
constexpr std::uint32_t capacity(int view) {
    const Limits most = limits(view + 1);
    const std::size_t discs = most.puffs + kMostFlameShapes, small = most.sparks + most.marks;
    return std::uint32_t(kMatrixBytes + discs * (13 * 16 + 9 * 8 + 8) + small * (4 * 16 + 4 * 8) + 160 * 8);
}

class List {
public:
    List(std::uint8_t* rdram, std::uint32_t address, std::uint32_t bytes) : rdram(rdram), address(address), bytes(bytes) {
        commands.clear();
        vertices.clear();
    }
    void command(std::uint32_t a, std::uint32_t b = 0) { commands.push_back(a); commands.push_back(b); }
    void extension(std::uint32_t code) { command((RT64_EXTENDED_OPCODE << 24) | code); }
    void group(std::uint32_t id, bool interpolate) {
        GfxCommand c[2]{};
        if (interpolate) gEXMatrixGroupDecomposed(c, id, G_EX_PUSH, 0, G_EX_COMPONENT_AUTO, G_EX_COMPONENT_AUTO, G_EX_COMPONENT_AUTO,
            G_EX_COMPONENT_AUTO, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE,
            G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP);
        else gEXMatrixGroup(c, id, G_EX_INTERPOLATE_SIMPLE, G_EX_PUSH, 0, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP,
            G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE,
            G_EX_ASPECT_AUTO, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP);
        for (const GfxCommand& part : c) command(part.values.word0, part.values.word1);
    }
    void end_group() {
        GfxCommand c{};
        gEXPopMatrixGroup(&c, 0);
        command(0xBD000000u); // pop the matrix
        command(c.values.word0, c.values.word1);
    }
    void matrix(std::uint32_t at) { command(0x01060040u, at); } // load, after a push
    void multiply(std::uint32_t at) { command(0x01000040u, at); }
    // Loads the shapes and draws them. With `marks` each shape has its own opacity.
    void shapes(const Mesh& mesh, Point origin, bool marks) {
        std::uint32_t used = kSlots, opacity = 256;
        triangles.clear();
        for (std::size_t i = 0; i < mesh.shapes.size(); ++i) {
            const Shape& shape = mesh.shapes[i];
            if (used + shape.count > kSlots) {
                flush();
                // As many whole shapes as fit.
                std::uint32_t count = 0;
                for (std::size_t k = i; k < mesh.shapes.size() && count + mesh.shapes[k].count <= kSlots; ++k) count += mesh.shapes[k].count;
                command(0x04000000u | (kFirstSlot << 17) | (count << 10) | (count * 16 - 1), vertex_address());
                for (std::uint32_t k = 0; k < count; ++k) add(mesh.vertices[shape.first + k], origin);
                used = 0;
            }
            if (marks && shape.opacity != opacity) {
                flush();
                opacity = shape.opacity;
                command(0xE7000000u);
                command(0xFA000000u, 0x01010100u | opacity);
            }
            for (std::uint32_t k = 0; k + 2 < shape.index_count; k += 3) {
                const std::uint8_t* v = &mesh.indices[shape.first_index + k];
                const std::uint32_t base = kFirstSlot + used;
                triangles.push_back(((base + v[0]) << 17) | ((base + v[1]) << 9) | ((base + v[2]) << 1));
            }
            used += shape.count;
        }
        flush();
    }
    // Writes everything and returns the address of the first command, or 0 when it does not fit.
    std::uint32_t finish() {
        const std::uint32_t at = vertex_address();
        if (at - address + commands.size() * 4 > bytes) return 0;
        store(rdram, address + kMatrixBytes, vertices.data(), vertices.size());
        store(rdram, at, commands.data(), commands.size());
        return at;
    }

private:
    std::uint32_t vertex_address() const { return address + kMatrixBytes + std::uint32_t(vertices.size()) * 4; }
    void flush() {
        std::size_t i = 0;
        for (; i + 1 < triangles.size(); i += 2) command(0xB1000000u | triangles[i], triangles[i + 1]);
        if (i < triangles.size()) command(0xBF000000u, triangles[i]);
        triangles.clear();
    }
    void add(const Vertex& vertex, Point origin) {
        const Point p = vertex.at - origin;
        const auto part = [](float v) { return std::uint32_t(std::uint16_t(lambo::rain::coordinate(std::clamp(v, -32767.0f, 32767.0f)))); };
        for (std::uint32_t w : {part(p.x) << 16 | part(p.y), part(p.z) << 16, 0u, vertex.rgba}) vertices.push_back(w);
    }
    std::uint8_t* rdram;
    std::uint32_t address, bytes;
    static inline std::vector<std::uint32_t> commands, vertices, triangles; // reused storage
};

// `ahead` is the share of an update that the picture is past the effects.
void draw(std::uint8_t* rdram, const Effects& effects, float ahead, int view, int players) {
    const auto at = std::uint32_t(view + 1) * 4;
    View from{{real(rdram, kCameraX + at), real(rdram, kCameraY + at), real(rdram, kCameraZ + at)},
        real(rdram, kForwardX + at), real(rdram, kForwardZ + at), 1.0f - 0.62f * lambo::weather::now(rdram).state.dark, ahead};
    static Mesh marks, puffs, sparks;
    static std::array<Mesh, kCars> flames;
    std::array<std::uint32_t, kCars> matrices{};
    std::size_t burning = 0;
    const Limits most = limits(players);
    mark_mesh(effects, from, most.marks, marks);
    puff_mesh(effects, from, most.puffs, puffs);
    spark_mesh(effects, from, most.sparks, sparks);
    bool any = !marks.shapes.empty() || !puffs.shapes.empty() || !sparks.shapes.empty();
    for (int number = 0; number < kCars; ++number) {
        const auto i = std::size_t(number);
        flames[i].clear();
        if (effects.flame(number).left <= 0 || burning == kMostFlames) continue;
        const std::uint32_t record = car_of(rdram, number + 1);
        const int matrix = record ? half(rdram, record + kVehicleMatrix) : -1;
        if (matrix < 0 || matrix + 4 > kSceneMatrixCount) continue; // this view does not show the car
        flame_mesh(effects.flame(number), exhaust_of(rdram, number, record), flames[i]);
        ++burning;
        matrices[i] = kSceneMatrices + std::uint32_t(matrix) * 64;
        any |= !flames[i].shapes.empty();
    }
    const int slot = lambo::rain::task_slot(rdram);
    if (!any || slot < 0) return;
    Buffer& buffer = buffers[std::size_t(slot)][std::size_t(view)];
    const std::uint32_t bytes = capacity(view);
    if (!buffer.address) buffer = {lambo::rain::task_storage(rdram, bytes), bytes};
    if (!buffer.address) return;

    // Vertices are relative to a point near the viewer, on the ground plane like the game's own marks.
    const Point origin{std::round(from.eye.x / 256.0f) * 256.0f, 0, std::round(from.eye.z / 256.0f) * 256.0f};
    std::array<std::uint32_t, 16> scale{};
    for (std::uint32_t i = 0; i < 16; ++i) scale[i] = std::uint32_t(word(rdram, kWorldScale + i * 4));
    store(rdram, buffer.address, scale.data(), scale.size());
    for (std::uint32_t axis = 0; axis < 3; ++axis) {
        const auto fixed = std::int32_t((axis == 0 ? origin.x : axis == 2 ? origin.z : 0.0f) * 0.01f * 65536.0f);
        half(rdram, buffer.address + (12 + axis) * 2) = std::int16_t(fixed >> 16);
        half(rdram, buffer.address + 32 + (12 + axis) * 2) = std::int16_t(fixed & 0xFFFF);
    }

    List list(rdram, buffer.address, bytes);
    list.command(0xE7000000u);
    for (std::uint32_t code : {G_EX_PUSHOTHERMODE_V1, G_EX_PUSHCOMBINE_V1, G_EX_PUSHPRIMCOLOR_V1, G_EX_PUSHGEOMETRYMODE_V1}) list.extension(code);
    list.command(0xB6000000u, 0xFFFFFFFFu);
    const auto soft = [&] {
        list.command(0xBA000020u, 0x000000F0u); // one cycle, no dither
        list.command(0xB9000020u, 0x005049D8u); // see-through surface: compares depth, writes none
        list.command(0xFCFFFFFFu, 0xFFFE793Cu); // colour and opacity of the vertices
        list.command(0xB7000000u, 0x00000205u);
    };
    const std::uint32_t place = 0x10000000u | std::uint32_t((view + 1) & 3) << 16;
    if (!marks.shapes.empty() || !puffs.shapes.empty()) {
        list.group(place | 0xFF00u, false);
        list.matrix(buffer.address);
        if (!marks.shapes.empty()) {
            // The modes of the game's own marks: fog, the depth of the road, one colour for each piece.
            list.command(0xBA000020u, 0x00100000u);
            list.command(0xB9000020u, 0xC8104A50u);
            list.command(0xFCFFFFFFu, 0xFFFE7638u);
            list.command(0xB7000000u, 0x00010205u);
            list.shapes(marks, origin, true);
            list.command(0xE7000000u);
            list.command(0xB6000000u, 0xFFFFFFFFu);
        }
        if (!puffs.shapes.empty()) {
            soft();
            list.shapes(puffs, origin, false);
        }
        list.end_group();
    }
    // These groups glow (docs/post-processing.md).
    if (!sparks.shapes.empty() || std::any_of(flames.begin(), flames.end(), [](const Mesh& flame) { return !flame.shapes.empty(); })) soft();
    if (!sparks.shapes.empty()) {
        list.group(place | lambo::scene::kEmissiveGroup | 0xFF01u, false);
        list.matrix(buffer.address);
        list.shapes(sparks, origin, false);
        list.end_group();
    }
    for (std::uint32_t i = 0; i < kCars; ++i) {
        if (flames[i].shapes.empty()) continue;
        list.group(place | lambo::scene::kEmissiveGroup | (0xFF10u + i), true); // moves with the car between two updates
        // Like the car's own: its place, the scale and three turns.
        list.matrix(matrices[i]);
        list.multiply(kWorldScale);
        for (std::uint32_t turn = 1; turn <= 3; ++turn) list.multiply(matrices[i] + turn * 64);
        list.shapes(flames[i], {}, false);
        list.end_group();
    }
    list.command(0xE7000000u);
    for (std::uint32_t code : {G_EX_POPGEOMETRYMODE_V1, G_EX_POPPRIMCOLOR_V1, G_EX_POPCOMBINE_V1, G_EX_POPOTHERMODE_V1}) list.extension(code);
    list.command(0xB8000000u);
    const std::uint32_t first = list.finish();
    if (!first || !lambo::rain::append_list(rdram, first)) LAMBO_LOG_WARN("vfx", "a view's effects do not fit; not drawn\n");
}

} // namespace

extern "C" void lambo_vfx_restart(void) {
    effects.reset();
    touches.clear();
    last_update = {};
    exhaust_model = {};
}

extern "C" void lambo_vfx_frame(std::uint8_t* rdram) {
    const bool now = enabled(rdram);
    if (!now && active_race) lambo_vfx_restart();
    active_race = now;
    // The walls that earlier ticks of this update touched still count.
    if (!lambo::ticks::is_open(rdram)) touches.clear();
}

extern "C" void lambo_vfx_view(std::uint8_t* rdram) {
    const int players = half(rdram, LAMBO_GUEST_PLAYER_COUNT_ADDR), view = half(rdram, kViewport) - 1;
    // The game asks once more after the last view.
    if (!active_race || players < 1 || players > kPlayers || view < 0 || view >= players) return;
    if (lambo::viewer::watching()) {
        float ahead = 0;
        const Effects& then = lambo::viewer::shown_effects(ahead);
        draw(rdram, then, ahead, view, players);
        return;
    }
    if (view == 0) update(rdram);
    const float share = lambo::ticks::share();
    draw(rdram, effects, share < 1 ? share : 0, view, players);
}

// Whether the game draws its own smoke and tire marks. Answer in v0.
extern "C" void lambo_original_effects(std::uint8_t* rdram, recomp_context* ctx) {
    ctx->r2 = enabled(rdram) ? 0 : 1;
}

// A corner of a car touched a wall: the car's channel in a0 and the place in a1 and a2, floats.
extern "C" void lambo_wall_touch(std::uint8_t* rdram, recomp_context* ctx) {
    if (!active_race || touches.size() >= 32) return;
    const std::uint32_t car = car_of(rdram, static_cast<std::int32_t>(ctx->r4));
    if (!car) return;
    const auto number = [](gpr value) {
        const auto bits = static_cast<std::uint32_t>(value);
        float result;
        std::memcpy(&result, &bits, sizeof(result));
        return result;
    };
    const Point middle = point(rdram, car + offsetof(LamboVehicleRecord, position));
    Touch touch;
    touch.car = static_cast<std::int32_t>(ctx->r4);
    touch.at = {number(ctx->r5), middle.y, number(ctx->r6)};
    touch.velocity = point(rdram, car + offsetof(LamboVehicleRecord, velocity_x));
    const Point in = middle - touch.at;
    const float reach = std::sqrt(in.x * in.x + in.z * in.z);
    if (!(reach > 1.0f && reach < 1000.0f)) return;
    touch.away = {in.x / reach, 0, in.z / reach};
    touch.strength = std::sqrt(touch.velocity.x * touch.velocity.x + touch.velocity.z * touch.velocity.z);
    for (const Touch& other : touches) if (same_corner(other, touch)) return;
    touches.push_back(touch);
}
