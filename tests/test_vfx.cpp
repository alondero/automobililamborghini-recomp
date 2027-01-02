// The "Modern" smoke, sparks, flames and tire marks: first the simulation alone, then the
// display lists that it writes into guest memory. docs/modern-effects.md.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "lambo_config.h"
#include "viewer_off.h"
#include "lambo_guest_calls.h"
#include "lambo_log.h"
#include "lambo_mod_gameplay.h"
#include "lambo_night.h"
#include "lambo_physics.h"
#include "lambo_render_aspect.h"
#include "lambo_scene_effects.h"
#include "lambo_vehicle.h"
#include "lambo_vfx.h"
#include "rt64_extended_gbi.h"

using namespace lambo::vfx;

namespace {
int style = 1;
std::array<std::optional<LamboVehicleTelemetry>, 4> samples;
constexpr int kRival = 6; // the channel of a computer car
std::optional<lambo::physics::ComputerCar> rival;
std::map<std::uint32_t, std::size_t> blocks; // guest heap, by address
std::size_t heap_used = 0x1000000;
int frees = 0;
constexpr std::size_t kGuard = 64;

void require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAILED: %s\n", message); std::exit(1); }
}
} // namespace

// The rest of the port.
volatile int g_log_threshold = LAMBO_LEVEL_WARN;
void lambo_log_write(LamboLogLevel level, const char*, const char* text, ...) { if (level >= LAMBO_LEVEL_WARN) require(false, text); }
int lambo::config::choice(Choice) { return style; }
std::optional<LamboVehicleTelemetry> lambo::physics::latest_sample(int player) { return samples[std::size_t(player - 1)]; }
std::optional<lambo::physics::ComputerCar> lambo::physics::computer_car(int channel) { return channel == kRival ? rival : std::nullopt; }
namespace lambo::wdc { void billboard_viewport(uint8_t*, bool) {} void draw_actors(uint8_t*, uint32_t) {} }
extern "C" float lambo_sky_target_aspect() { return 16.0f / 9; }
namespace recomp {
void* alloc(uint8_t* ram, size_t size) {
    uint8_t* block = ram + heap_used;
    blocks[std::uint32_t(0x80000000u + heap_used)] = size;
    std::memset(block + size, 0xA5, kGuard);
    heap_used += (size + kGuard + 15) & ~std::size_t(15);
    return block;
}
void free(uint8_t*, void*) { ++frees; }
}

namespace {

// Three players shift, slide and scrape; the fourth drives on grass.
std::array<Car, kCars> busy_cars(int update) {
    std::array<Car, kCars> cars{};
    for (int player = 0; player < kPlayers; ++player) {
        Car& car = cars[std::size_t(player)];
        car.present = true;
        car.velocity = {0, 0, 60};
        car.speed = 65;
        car.engine_speed = 7000;
        car.gear = 2 + update / 20 % 2;
        car.throttle = 1;
        for (int i = 0; i < 4; ++i)
            car.wheels[std::size_t(i)] = {{float(player * 500 + (i & 1) * 170), 100, float(update % 100) * 60 + float(i / 2) * 260}, true, player == 3 ? 2 : 0, 0.9f, 0.0f};
    }
    return cars;
}

void check_mesh(const Mesh& mesh, std::size_t most) {
    require(mesh.shapes.size() <= most, "a mesh stays in its budget");
    std::size_t vertices = 0, indices = 0;
    for (const Shape& shape : mesh.shapes) {
        require(shape.first == vertices && shape.first_index == indices, "shapes are packed in order");
        require(shape.count <= kShapeVertices && shape.index_count % 3 == 0, "a shape fits one load");
        for (std::uint32_t i = 0; i < shape.index_count; ++i) require(mesh.indices[shape.first_index + i] < shape.count, "a triangle uses its own shape");
        vertices += shape.count;
        indices += shape.index_count;
    }
    require(vertices == mesh.vertices.size() && indices == mesh.indices.size(), "nothing is left over");
    for (const Vertex& v : mesh.vertices) require(std::isfinite(v.at.x + v.at.y + v.at.z), "every vertex is finite");
}

void simulation() {
    Effects effects, again;
    Mesh mesh;
    const Touch touch{{0, 120, 300}, {0, 0, 60}, {1, 0, 0}, 60};
    std::size_t most_puffs = 0, most_sparks = 0;
    for (int update = 0; update < 3600; ++update) {
        for (Effects* each : {&effects, &again}) each->step(busy_cars(update), {touch, touch}, false);
        most_puffs = std::max(most_puffs, effects.puffs().size());
        most_sparks = std::max(most_sparks, effects.sparks().size());
        require(effects.marks().size() <= kMarks, "the marks stay in their ring");
        for (const Puff& puff : effects.puffs()) require(puff.age < puff.life && puff.life < 60, "smoke ends");
        for (std::size_t i = 1; i < effects.puffs().size(); ++i)
            require(effects.puffs()[i - 1].age >= effects.puffs()[i].age, "smoke is kept oldest first, so a full pool drops the oldest");
        for (const Spark& spark : effects.sparks()) require(spark.at.y >= spark.floor && spark.life < 30, "sparks end, above the ground");
        if (update % 97) continue;
        for (int players : {1, 2, 4}) {
            const View view{{0, 200, -400}, 0, 1, 1};
            puff_mesh(effects, view, limits(players).puffs, mesh); check_mesh(mesh, limits(players).puffs);
            spark_mesh(effects, view, limits(players).sparks, mesh); check_mesh(mesh, limits(players).sparks);
            mark_mesh(effects, view, limits(players).marks, mesh); check_mesh(mesh, limits(players).marks);
        }
    }
    require(most_puffs == kPuffs && most_sparks == kSparks, "the test fills the pools");
    require(effects.marks().size() == kMarks, "the test fills the ring of marks");
    const Counters &a = effects.counters(), &b = again.counters();
    require(a.flames == b.flames && a.sparks == b.sparks && a.smoke_puffs == b.smoke_puffs && a.skid_quads == b.skid_quads, "the same race looks the same");
    require(a.flames > 100 && a.sparks && a.smoke_puffs && a.skid_quads, "every effect ran");
    // Without a car nothing new starts, and everything but the marks ends.
    for (int i = 0; i < 80; ++i) effects.step({}, {}, false);
    require(effects.puffs().empty() && effects.sparks().empty() && effects.flame(0).left == 0, "effects end by themselves");
    require(effects.marks().size() == kMarks, "marks stay on the road");
    effects.reset();
    require(effects.marks().empty(), "a new race has a clean road");
}

void corners() {
    const Touch scrape{{0, 120, 300}, {0, 0, 60}, {1, 0, 0}, 60, 1};
    Touch other = scrape;
    other.at = {30, 122, 340};
    require(same_corner(scrape, other), "a corner that is reported again is one touch");
    other.car = 2;
    require(!same_corner(scrape, other), "two cars side by side both have sparks");
    other = scrape;
    other.at.z += 200;
    require(!same_corner(scrape, other), "the other end of the car is another corner");
    other = scrape;
    other.at.y += 200;
    require(!same_corner(scrape, other), "so is a place above it");

    // Sparks bounce on the ground, slow contact has none, and one touch has a limit.
    Effects effects;
    Touch slow = scrape;
    slow.strength = 6;
    effects.step({}, {slow}, false);
    require(effects.sparks().empty(), "a gentle touch has no sparks");
    Touch hard = scrape;
    hard.strength = 1000;
    effects.step({}, {hard}, false);
    require(effects.sparks().size() == 16, "a hard touch has its limit of sparks");
    bool bounced = false;
    std::vector<float> rise;
    for (int i = 0; i < 25; ++i) {
        rise.clear();
        for (const Spark& spark : effects.sparks()) rise.push_back(spark.velocity.y);
        const auto before = effects.sparks().size();
        effects.step({}, {}, false);
        if (effects.sparks().size() == before)
            for (std::size_t k = 0; k < before; ++k) bounced |= rise[k] < 0 && effects.sparks()[k].velocity.y > 0;
    }
    require(bounced && effects.sparks().empty(), "sparks bounce, then end");
}

void triggers() {
    std::array<Car, kCars> cars{};
    Car& car = cars[0];
    car.present = true; car.speed = 100; car.gear = 2; car.throttle = 1; car.engine_speed = 6000;
    for (Wheel& wheel : car.wheels) wheel.grounded = true;
    const auto flames = [&](auto change) {
        Effects effects;
        effects.step(cars, {}, false);
        auto next = cars;
        change(next[0]);
        effects.step(next, {}, false);
        return effects.counters().flames;
    };
    require(flames([](Car& c) { c.gear = 3; }) == 0, "a shift at low speed of the engine has no flame");
    car.engine_speed = 7000;
    require(flames([](Car&) {}) == 0, "full throttle alone has no flame");
    require(flames([](Car& c) { c.gear = 3; c.engine_speed = 5000; }) == 1, "an upshift at the limit has a flame");
    require(flames([](Car& c) { c.gear = 1; c.engine_speed = 8000; }) == 1, "a downshift has a flame");
    require(flames([](Car& c) { c.throttle = 0; }) == 1, "lifting off has a flame");
    require(flames([](Car& c) { c.gear = 0; }) == 0, "neutral has no flame");

    // Grip leaves nothing, a slide leaves smoke and a mark, grass only dust. Rain has less smoke.
    const auto drive = [&](int surface, float slip, bool grounded, bool wet) {
        Effects effects;
        for (int i = 0; i < 200; ++i) {
            for (std::size_t k = 0; k < 4; ++k) car.wheels[k] = {{float(k) * 100, 0, float(i) * 80}, grounded, surface, slip, 0};
            effects.step(cars, {}, wet);
        }
        return effects.counters();
    };
    const Counters grip = drive(0, 0.7f, true, false), slide = drive(0, 0.95f, true, false), grass = drive(2, 0, true, false);
    // Wheelspin alone, as on a start, smokes too.
    Effects start;
    for (int i = 0; i < 100; ++i) {
        for (std::size_t k = 0; k < 4; ++k) car.wheels[k] = {{float(k) * 100, 0, 0}, true, 0, 0, 4.0f};
        start.step(cars, {}, false);
    }
    require(start.counters().smoke_puffs > 50, "a spinning wheel smokes");
    const Counters jump = drive(0, 0.95f, false, false), rain = drive(0, 0.95f, true, true);
    require(!grip.smoke_puffs && !grip.skid_quads, "a tire in an ordinary fast corner leaves nothing");
    const Counters edge = drive(0, 0.8f, true, false);
    require(edge.skid_quads > 600 && !edge.smoke_puffs, "a tire near its limit leaves a faint mark before it smokes");
    require(slide.smoke_puffs > 200 && slide.skid_quads > 600, "a slide leaves smoke and marks");
    require(grass.smoke_puffs > 100 && !grass.skid_quads, "grass gives dust and no marks");
    require(!jump.smoke_puffs && !jump.skid_quads, "a wheel in the air leaves nothing");
    require(rain.smoke_puffs < slide.smoke_puffs, "a wet road smokes less");
    // A car that was put back on the track draws no line across it.
    Effects moved;
    for (int i = 0; i < 4; ++i) {
        for (std::size_t k = 0; k < 4; ++k) car.wheels[k] = {{0, 0, i * 5000.0f}, true, 0, 0.95f, 0};
        moved.step(cars, {}, false);
    }
    require(moved.counters().skid_quads == 0, "no mark between two distant places");

    Mesh mesh;
    Flame flame{kFlameUpdates, 1.0f, 7};
    flame_mesh(flame, {}, mesh);
    check_mesh(mesh, kFlameShapes);
    require(mesh.shapes.size() == kFlameShapes, "two pipes burn");
    for (const Vertex& v : mesh.vertices) require(v.at.z <= Exhaust{}.z && v.at.z > Exhaust{}.z - 100, "fire is behind the car");
    flame.left = 0;
    flame_mesh(flame, {}, mesh);
    require(mesh.shapes.empty(), "a flame ends");
}

// ------------------------------------------------------------------ guest memory

struct Guest {
    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x4000000);
    std::uint8_t* rdram = memory.data();
    std::int32_t& w(std::uint32_t a) { return MEM_W(0, static_cast<gpr>(std::int32_t(a))); }
    std::int16_t& h(std::uint32_t a) { return MEM_H(0, static_cast<gpr>(std::int32_t(a))); }
    void f(std::uint32_t a, float v) { std::memcpy(&w(a), &v, 4); }
    int slot = 0;
    std::uint32_t root = 0;

    void begin() {
        const std::uint32_t task = 0x800BF240u + std::uint32_t(slot) * 0x7A50u;
        root = task + 0x1C0u;
        w(0x800A2BFC) = std::int32_t(task);
        w(0x800A39CC) = std::int32_t(root + 8);
        for (std::uint32_t i = 0; i < 8; ++i) { w(root + i * 8) = std::int32_t(0xE7000000u); w(root + i * 8 + 4) = 0; }
        w(root + 56) = std::int32_t(0xB8000000u);
        lambo_rain_frame(rdram);
        lambo_vfx_frame(rdram);
    }
    // Returns the display lists that were added to the frame.
    std::vector<std::uint32_t> finish() {
        std::vector<std::uint32_t> lists;
        lambo_rain_publish(rdram, root, 64);
        if (std::uint32_t(w(root)) != 0xE7000000u) {
            const std::uint32_t copy = std::uint32_t(w(root + 20)); // the wrapper's third command calls the copied frame
            for (std::uint32_t at = copy; std::uint32_t(w(at)) != 0xB8000000u; at += 8)
                if (std::uint32_t(w(at)) == 0x06000000u) lists.push_back(std::uint32_t(w(at + 4)));
        }
        slot ^= 1;
        return lists;
    }
    // Walks one list. Returns its number of triangles.
    int check(std::uint32_t list) {
        auto block = blocks.upper_bound(list);
        require(block != blocks.begin(), "a list is in the guest heap");
        --block;
        const std::uint32_t first = block->first, end = first + std::uint32_t(block->second);
        for (std::size_t i = 0; i < kGuard; ++i) require(memory[end - 0x80000000u + i] == 0xA5, "a list stays in its block");
        int modes = 0, matrices = 0, groups = 0, triangles = 0;
        std::set<std::uint32_t> loaded;
        const auto triangle = [&](std::uint32_t word) {
            for (int shift : {17, 9, 1}) {
                const std::uint32_t vertex = word >> shift & 0x7F;
                require(vertex >= 32 && vertex <= 94, "vertices stay in slots 32 to 94");
                require(loaded.count(vertex) == 1, "a triangle uses loaded vertices");
            }
            ++triangles;
        };
        for (std::uint32_t at = list;; at += 8) {
            require(at < end, "a list ends inside its block");
            const std::uint32_t a = std::uint32_t(w(at)), b = std::uint32_t(w(at + 4));
            if (a == 0xB8000000u) break;
            if (a >> 24 == 0x04) {
                const std::uint32_t slot_ = a >> 17 & 0x7F, count = a >> 10 & 0x7F;
                require(slot_ == 32 && count >= 1 && count <= 63 && (a & 0x3FF) == count * 16 - 1, "a load fills slots from 32");
                require(b >= first && b + count * 16 <= end, "vertices come from the block");
                loaded.clear();
                for (std::uint32_t i = 0; i < count; ++i) loaded.insert(slot_ + i);
            } else if (a >> 24 == 0xB1) { triangle(a); triangle(b); }
            else if (a >> 24 == 0xBF) triangle(b);
            else if (a == 0x01060040u) ++matrices;
            else if (a == 0x01000040u) require(matrices == 1, "a turn belongs to a pushed matrix");
            else if (a == 0xBD000000u) { --matrices; loaded.clear(); }
            else if (a >> 24 == RT64_EXTENDED_OPCODE) {
                switch (a & 0xFFFFFFu) {
                case G_EX_PUSHOTHERMODE_V1: case G_EX_PUSHCOMBINE_V1: case G_EX_PUSHPRIMCOLOR_V1: case G_EX_PUSHGEOMETRYMODE_V1: ++modes; break;
                case G_EX_POPOTHERMODE_V1: case G_EX_POPCOMBINE_V1: case G_EX_POPPRIMCOLOR_V1: case G_EX_POPGEOMETRYMODE_V1: --modes; break;
                case G_EX_MATRIXGROUP_V1: ++groups; group_ids.insert(b); at += 8; break;
                case G_EX_POPMATRIXGROUP_V1: --groups; break;
                default: require(false, "an unknown extended command");
                }
            }
            require(modes >= 0 && matrices >= 0 && matrices <= 1 && groups >= 0 && groups <= 1, "states are popped after they are pushed");
        }
        require(modes == 0 && matrices == 0 && groups == 0, "the list leaves the state as it was");
        return triangles;
    }
    std::set<std::uint32_t> group_ids;
};

void touch_wall(Guest& guest, int channel, float x, float z) {
    recomp_context ctx{};
    std::int32_t bits;
    ctx.r4 = channel;
    std::memcpy(&bits, &x, 4); ctx.r5 = bits;
    std::memcpy(&bits, &z, 4); ctx.r6 = bits;
    lambo_wall_touch(guest.rdram, &ctx);
}

void display_lists() {
    Guest guest;
    constexpr int kModeRace = 1, kModeDemo = 4;
    guest.h(LAMBO_GUEST_GAME_STATE_ADDR) = 8;
    guest.h(LAMBO_GUEST_RACE_MODE_ADDR) = kModeRace;
    std::uint32_t update = 0;
    bool quiet = false; // the players only drive
    const auto frame = [&](int players, bool paused) {
        guest.begin();
        guest.h(LAMBO_GUEST_PLAYER_COUNT_ADDR) = std::int16_t(players);
        guest.h(0x800CE808) = paused;
        if (!paused) ++update;
        for (int player = 0; player < 4; ++player) {
            if (player >= players) { samples[std::size_t(player)].reset(); continue; }
            const std::uint32_t car = LAMBO_VEHICLE_BASE + std::uint32_t(player) * sizeof(LamboVehicleRecord);
            guest.h(car) = 8;
            guest.h(car + offsetof(LamboVehicleRecord, channel)) = std::int16_t(player + 1);
            const float z = float(update % 50) * 60;
            guest.f(car + offsetof(LamboVehicleRecord, position), float(player) * 500);
            guest.f(car + offsetof(LamboVehicleRecord, position) + 8, z);
            guest.f(car + offsetof(LamboVehicleRecord, velocity_x) + 8, 60);
            guest.f(car + offsetof(LamboVehicleRecord, facing_z), 1);
            guest.h(car + 0x56) = 4;
            LamboVehicleTelemetry sample{};
            sample.update = update; sample.speed = 100; sample.engine_speed = 7000; sample.gear = quiet ? 1 : 1 + int(update / 10 % 2); sample.throttle = 1;
            for (int i = 0; i < 4; ++i) {
                sample.wheel[i].grounded = 1;
                sample.wheel[i].slip = quiet ? 0.0f : 0.95f;
                const std::uint32_t at = 0x800BF0E0u + std::uint32_t(player * 4 + i) * 12;
                guest.f(at, float(player * 500 + i * 60)); guest.f(at + 4, 0); guest.f(at + 8, z);
            }
            samples[std::size_t(player)] = sample;
            if (!paused && !quiet) touch_wall(guest, player + 1, float(player) * 500 - 100, z + 200);
        }
        for (int view = 1; view <= players; ++view) {
            guest.h(0x800CE6A6) = std::int16_t(view);
            guest.f(0x80900600u + std::uint32_t(view) * 4, 0); guest.f(0x80900700u + std::uint32_t(view) * 4, 200);
            guest.f(0x80900800u + std::uint32_t(view) * 4, -600); guest.f(0x80900C00u + std::uint32_t(view) * 4, 1);
            lambo_vfx_view(guest.rdram);
        }
        guest.h(0x800CE6A6) = std::int16_t(players + 1);
        lambo_vfx_view(guest.rdram); // the game asks once more before the HUD
        return guest.finish();
    };
    const auto original = [&] { recomp_context ctx{}; lambo_original_effects(guest.rdram, &ctx); return ctx.r2 != 0; };

    require(!original(), "the game's own smoke and marks are replaced");
    std::size_t settled = 0;
    for (int race = 0; race < 6; ++race) {
        const int players = 1 + race % 4;
        for (int i = 0; i < 600; ++i) {
            const auto lists = frame(players, false);
            require(lists.size() == std::size_t(i < 2 && lists.empty() ? 0 : players), "each view has one list");
            for (std::uint32_t list : lists) require(guest.check(list) > 0, "a list draws something");
        }
        // A pause keeps the picture: the same triangles, and no new ones.
        const int before = guest.check(frame(players, true)[0]);
        for (int i = 0; i < 4; ++i) require(guest.check(frame(players, true)[0]) == before, "nothing moves in a pause");
        if (race == 3) settled = blocks.size();
        if (race % 2) lambo_vfx_restart();
        else {
            guest.h(LAMBO_GUEST_GAME_STATE_ADDR) = 5;
            require(frame(players, false).empty() && original(), "nothing is drawn outside a race");
            guest.h(LAMBO_GUEST_GAME_STATE_ADDR) = 8;
        }
        require(frame(players, true).empty(), "a new race starts clean");
    }
    require(blocks.size() == settled && frees == 0 && settled <= 2 * 4 + 2, "the guest heap stops growing");
    bool glow = false, plain = false;
    for (std::uint32_t id : guest.group_ids) ((id & lambo::scene::kEmissiveGroupMask) == lambo::scene::kEmissiveGroup ? glow : plain) = true;
    require(glow && plain, "fire glows and smoke does not");

    // A computer car that slides near the player leaves smoke and marks; one far away leaves nothing.
    guest.h(LAMBO_GUEST_RACE_MODE_ADDR) = kModeRace;
    const auto slide_rival = [&](float distance) {
        lambo_vfx_restart();
        const std::uint32_t car = LAMBO_VEHICLE_BASE + 9 * std::uint32_t(sizeof(LamboVehicleRecord));
        guest.h(car) = 8;
        guest.h(car + offsetof(LamboVehicleRecord, channel)) = kRival;
        guest.h(car + 0x56) = -1;
        int triangles = 0;
        for (int i = 0; i < 60; ++i) {
            const float z = distance + float(i) * 60;
            guest.f(car + offsetof(LamboVehicleRecord, position) + 8, z);
            rival.emplace();
            rival->sample.update = std::uint32_t(i + 1);
            for (int k = 0; k < 4; ++k) {
                rival->sample.wheel[k].grounded = 1;
                rival->sample.wheel[k].slip = 0.95f;
                rival->ground[k][0] = float(k) * 60; rival->ground[k][2] = z;
            }
            quiet = true;
            const auto lists = frame(1, false);
            quiet = false;
            triangles = lists.empty() ? 0 : guest.check(lists[0]);
        }
        rival.reset();
        guest.h(car) = 0;
        return triangles;
    };
    require(slide_rival(500) > 100, "a computer car that slides leaves smoke and marks");
    require(slide_rival(50000) == 0, "a computer car far from every player leaves nothing");
    lambo_vfx_restart();

    style = 0;
    require(frame(1, false).empty() && original(), "Original draws nothing and leaves the game alone");
    style = 1;
    guest.h(LAMBO_GUEST_RACE_MODE_ADDR) = kModeDemo;
    require(frame(1, false).empty() && original(), "the title screen's demo is the original game");
}

} // namespace

int main() {
    simulation();
    triggers();
    corners();
    display_lists();
    std::puts("modern effects tests passed");
}
