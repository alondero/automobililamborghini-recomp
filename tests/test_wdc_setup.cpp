#include "lambo_wdc.h"
#include "lambo_wdc_track.h"
#include "lambo_wdc_scene_lists.h"
#include "lambo_log.h"
#include "librecomp/addresses.hpp"
#include "recomp.h"

#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <vector>

extern "C" int32_t lambo_wdc_row_residual(uint8_t*, uint32_t, unsigned);
extern "C" int lambo_wdc_near_row(uint8_t*);
extern "C" uint32_t lambo_wdc_map_percent(uint8_t*);
extern "C" void func_8004CCB4(uint8_t*, recomp_context*) {}
volatile int g_log_threshold = -1;
void lambo_log_write(LamboLogLevel, const char*, const char*, ...) {}

namespace {
constexpr size_t stock_size = 8 * 1024 * 1024;
constexpr size_t scene_capacity = 16 * 1024 * 1024;
constexpr uint32_t scene_base = 0x80000000 + stock_size;
size_t scene_length;
struct SceneMemoryScope {
    SceneMemoryScope() { lambo::wdc::reset_scene_memory(); }
    ~SceneMemoryScope() { lambo::wdc::reset_scene_memory(); }
};
}

// Fixed-size arena modeling RDRAM's scene allocation behind the real
// lambo_wdc_heap growth/free/reset logic.
void* recomp::alloc(uint8_t* rdram, size_t size) {
    if (!rdram || size > scene_capacity) return nullptr;
    scene_length = size;
    return rdram + stock_size;
}
void recomp::free(uint8_t*, void*) {}

namespace {
struct Span { int kind, row; uint32_t address, size; uint64_t hash; };
constexpr Span baseline[]{
#include "lambo_wdc_baseline.inc"
};
constexpr uint32_t pre_race_context = 0x80903000;

// Exercise the display-list encoding without requiring either cartridge.
bool wide_scene_coordinates() {
    using namespace lambo::wdc;
    SceneMemoryScope memory_scope;
    Course course;
    course.row_residuals[2] = 0x9c;
    course.row_residuals[3] = 0x40; // +40000 along X, row 0
    SceneTriangle triangle{};
    triangle.texture = untextured;
    triangle.vertices[0] = {45000, -37500, -90000, 32, 64, 255, 128, 64, 255};
    triangle.vertices[1].x = 44900;
    triangle.vertices[2].z = -89900;
    course.scene.triangles.push_back(triangle);

    std::vector<uint8_t> memory(stock_size + scene_capacity);
    SceneLists lists;
    if (!lists.install(memory.data(), course)) return false;
    auto word = [&](uint32_t address) {
        uint32_t value;
        std::memcpy(&value, memory.data() + (address - 0x80000000u), sizeof(value));
        return value;
    };
    const auto in_arena = [](uint32_t address, size_t bytes) {
        return address >= scene_base && uint64_t(address) + bytes <= scene_base + scene_length;
    };
    uint32_t pc = lists.rows[0];
    if (!in_arena(pc, 16) || word(pc) != 0x64000030 || word(pc + 4) != 0) return false;
    const uint32_t matrix = word(pc + 12);
    const std::array<float, 16> translation{1,0,0,0, 0,1,0,0, 0,0,1,0, 40000,0,0,1};
    if (!in_arena(matrix, sizeof(translation))) return false;
    for (size_t i = 0; i < translation.size(); ++i)
        if (std::bit_cast<float>(word(matrix + i * 4)) != translation[i]) return false;

    bool brightened = false, plain = false;
    bool positions_set = false, positions_reset = false, matrix_popped = false, backfaces_culled = false;
    for (pc += 16; in_arena(pc, 8); pc += 8) {
        const uint32_t command = word(pc);
        // The scenery exponent is K0 of G_SETCONVERT; the list leaves none behind.
        if (command >> 24 == 0xec) {
            brightened |= command == (0xec000000 | 220 << 13);
            plain = command == 0xec000000;
        }
        if (command == 0xb8000000) return brightened && plain && positions_set && positions_reset && matrix_popped && backfaces_culled;
        if (command == 0xb7000000 && (word(pc + 4) & 0x3000) == 0x2000) backfaces_culled = true;
        if (command == 0xbd000000) matrix_popped = true;
        if (command != 0x64000031) continue;
        if (!in_arena(pc, 16)) return false;
        if (word(pc + 4)) {
            const uint32_t xyz = word(pc + 8);
            if (!in_arena(xyz, 36)) return false;
            uint32_t address = xyz;
            for (const auto& vertex : triangle.vertices) {
                for (const int32_t coordinate : {vertex.x, vertex.y, vertex.z}) {
                    if (std::bit_cast<float>(word(address)) != static_cast<float>(coordinate)) return false;
                    address += 4;
                }
            }
            positions_set = true;
        } else {
            positions_reset = positions_set && word(pc + 8) == 0 && word(pc + 12) == 0;
        }
        pc += 8;
    }
    return false;
}

// USA 0x800102D4 lights each car by the collision vertex colours beneath it.
// Imported collision takes them from the WDC road the player sees.
bool surface_colours_follow_road_art() {
    using namespace lambo::wdc;
    using Rgb = std::array<uint8_t, 3>;
    Scene scene;
    auto add = [&](uint8_t row, int32_t y, std::array<Rgb, 3> colours, uint16_t billboard = 0) {
        SceneTriangle triangle{};
        triangle.texture = untextured;
        triangle.row = row;
        triangle.billboard = billboard;
        constexpr std::array<std::array<int32_t, 2>, 3> corners{{{-600, -600}, {600, -600}, {0, 600}}};
        for (size_t k = 0; k < 3; ++k) {
            const auto [r, g, b] = colours[k];
            triangle.vertices[k] = {corners[k][0], y, corners[k][1], 0, 0, r, g, b, 255};
        }
        scene.triangles.push_back(triangle);
    };
    const Rgb road{200, 180, 160}, underpass{20, 20, 20};
    add(sky_row, 0, {Rgb{0, 255, 0}, Rgb{0, 255, 0}, Rgb{0, 255, 0}});
    add(1, 10, {Rgb{255, 0, 0}, Rgb{255, 0, 0}, Rgb{255, 0, 0}}, 1);
    add(1, -1500, {underpass, underpass, underpass});
    add(1, 0, {road, road, road});
    add(0, 0, {Rgb{0, 0, 0}, Rgb{255, 255, 255}, Rgb{0, 0, 0}});
    // Row vertices are stored relative to their row origin.
    const std::vector<std::array<int32_t, 2>> origins{{0, 0}, {30000, -20000}};
    const SurfaceColours surface(scene, origins);
    const auto on_road = surface.at(30000, 40, -20000);
    const auto below = surface.at(30000, -1450, -20000);
    // The centroid of the graded triangle blends its corners equally.
    const auto graded = surface.at(0, 0, -200);
    return on_road == road && below == underpass && graded == Rgb{85, 85, 85} &&
           !surface.at(30000, 3000, -20000) && !surface.at(5000, 0, 5000);
}

// A closed route in metres, walked by legs. Heading is atan2(dx, dz), so a
// positive turn is a left-hand corner on Lamborghini's waypoints.
struct Route {
    struct Leg { double length, turn, radius; };
    std::vector<std::array<double, 2>> points;
    std::vector<double> corner_starts;
    double length = 0;

    explicit Route(const std::vector<Leg>& legs) {
        double x = 0, z = 0, heading = 0;
        points.push_back({x, z});
        for (const auto& leg : legs) {
            if (leg.turn) corner_starts.push_back(length);
            const double arc = leg.turn ? std::abs(leg.turn) * std::numbers::pi / 180 * leg.radius : leg.length;
            const int steps = std::max(1, static_cast<int>(arc * 4));
            for (int i = 0; i < steps; ++i) {
                heading += leg.turn * std::numbers::pi / 180 / steps;
                x += std::sin(heading) * arc / steps;
                z += std::cos(heading) * arc / steps;
                points.push_back({x, z});
            }
            length += arc;
        }
        points.pop_back();
    }
    std::array<double, 2> at(double fraction) const {
        const double position = (fraction - std::floor(fraction)) * points.size();
        const size_t i = static_cast<size_t>(position) % points.size();
        const auto& a = points[i];
        const auto& b = points[(i + 1) % points.size()];
        const double t = position - std::floor(position);
        return {a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])};
    }
};

constexpr unsigned main_waypoints = 250;

// Lay waypoints out as the importer does: 250 even main-loop points, then the
// pit lane alongside main 216..249 and 0..18.
void write_waypoints(uint8_t* rdram, const Route& route) {
    const uint32_t table = baseline[3].address;
    for (unsigned i = 0; i < lambo::wdc::waypoint_count; ++i) {
        const double position = i < 250 ? i : i <= 283 ? 216 + (i - 250) * 34.0 / 33 : 250 + (i - 283) * 18.0 / 22;
        const auto p = route.at(position / main_waypoints);
        MEM_W(0, static_cast<int32_t>(table + i * 16)) = std::bit_cast<int32_t>(static_cast<float>(p[0]));
        MEM_W(0, static_cast<int32_t>(table + i * 16 + 4)) = std::bit_cast<int32_t>(static_cast<float>(p[1] + (i < 250 ? 0 : 4)));
    }
}

int16_t& event_at(uint8_t* rdram, unsigned waypoint) {
    return MEM_H(0, static_cast<int32_t>(baseline[3].address + waypoint * 16 + 10));
}

bool turn_arrow(int16_t event) { return event >= 20 && event <= 25; }

// USA 0x8002A294 shows a turn arrow for 45 frames at waypoint events 20..25:
// right then left, each gentle, medium and sharp. Circuit 1's arrows describe
// Circuit 1, so an imported road needs its own.
bool turn_arrows_follow_imported_road() {
    std::vector<uint8_t> memory(stock_size);
    uint8_t* rdram = memory.data();
    // Point symmetry closes the loop. Each half turns left 90 (medium), right
    // 45 (gentle) and left 135 (sharp).
    const std::vector<Route::Leg> half{
        {300, 0, 0}, {0, 90, 60}, {300, 0, 0}, {0, -45, 150}, {300, 0, 0}, {0, 135, 40}};
    std::vector<Route::Leg> legs = half;
    legs.insert(legs.end(), half.begin(), half.end());
    const Route route(legs);
    write_waypoints(rdram, route);
    // Circuit 1's lap line, checkpoints, pit branches and pit sign, its tunnel
    // lamps, and its stale turn arrows on the main loop and in the pit lane.
    const std::array<std::pair<unsigned, int16_t>, 12> stock{{
        {0, 1}, {7, 24}, {17, 6}, {28, 3}, {59, 4}, {67, 23}, {95, 15}, {206, 25}, {216, 5}, {223, 26}, {244, 21}, {262, 24}}};
    for (const auto& [waypoint, event] : stock) event_at(rdram, waypoint) = event;

    lambo::wdc::rewrite_waypoint_events(rdram);

    for (const auto& [waypoint, event] : stock) {
        const int16_t now = event_at(rdram, waypoint);
        if (!turn_arrow(event) && event != 3 && event != 4 && now != event) return false;
        if ((event == 3 || event == 4) && now) return false;
    }
    std::vector<unsigned> arrows;
    for (unsigned i = 0; i < main_waypoints; ++i)
        if (turn_arrow(event_at(rdram, i))) arrows.push_back(i);
    constexpr std::array<int16_t, 6> expected{24, 20, 25, 24, 20, 25};
    if (arrows.size() != expected.size()) return false;
    for (size_t i = 0; i < arrows.size(); ++i) {
        if (event_at(rdram, arrows[i]) != expected[i]) return false;
        // Stock arrows stand 20 to 80 metres before the bend begins.
        const double lead = route.corner_starts[i] - arrows[i] * route.length / main_waypoints;
        if (lead < 20 || lead > 80) return false;
    }
    // The pit lane repeats the nearest main-loop arrow.
    const auto position = [rdram](unsigned i) {
        return std::array<float, 2>{
            std::bit_cast<float>(MEM_W(0, static_cast<int32_t>(baseline[3].address + i * 16))),
            std::bit_cast<float>(MEM_W(0, static_cast<int32_t>(baseline[3].address + i * 16 + 4)))};
    };
    unsigned pit_arrows = 0;
    for (unsigned i = main_waypoints; i < lambo::wdc::waypoint_count; ++i) {
        if (!turn_arrow(event_at(rdram, i))) continue;
        ++pit_arrows;
        const auto it = std::find_if(arrows.begin(), arrows.end(), [&](unsigned arrow) {
            const auto a = position(i), b = position(arrow);
            return std::hypot(a[0] - b[0], a[1] - b[1]) < 20 && event_at(rdram, arrow) == event_at(rdram, i);
        });
        if (it == arrows.end()) return false;
    }
    const auto pit_stretch = std::count_if(arrows.begin(), arrows.end(), [](unsigned i) { return i >= 216 || i <= 18; });
    if (pit_arrows != static_cast<unsigned>(pit_stretch) || !pit_stretch) return false;

    // An arrow moves aside rather than replace another event.
    for (unsigned i = 0; i < lambo::wdc::waypoint_count; ++i)
        if (turn_arrow(event_at(rdram, i))) event_at(rdram, i) = 0;
    event_at(rdram, arrows[0]) = 15;
    lambo::wdc::rewrite_waypoint_events(rdram);
    if (event_at(rdram, arrows[0]) != 15) return false;
    const bool moved = event_at(rdram, arrows[0] - 1) == 24 || event_at(rdram, arrows[0] + 1) == 24;

    // A gentle 600-metre circle needs no arrow.
    write_waypoints(rdram, Route({{0, 180, 600}, {0, 180, 600}}));
    for (unsigned i = 0; i < lambo::wdc::waypoint_count; ++i) event_at(rdram, i) = i == 7 ? 24 : 0;
    lambo::wdc::rewrite_waypoint_events(rdram);
    for (unsigned i = 0; i < lambo::wdc::waypoint_count; ++i)
        if (event_at(rdram, i)) return false;
    return moved;
}

double median_car_light(const lambo::wdc::Course& course) {
    std::vector<double> scales;
    for (unsigned i = 0; i < (lambo::wdc::stations + lambo::wdc::track_rows) * 2; ++i) {
        const uint8_t* rgb = &course.vertices[i * 16 + 12];
        scales.push_back((rgb[0] + rgb[1] + rgb[2]) / 512.0);
    }
    std::nth_element(scales.begin(), scales.begin() + scales.size() / 2, scales.end());
    return scales[scales.size() / 2];
}

bool instance_camera_buffers(std::vector<uint8_t>& live, const lambo::wdc::Course& course, uint32_t& actor_list) {
    const auto& scene = course.scene;
    const bool hawaii = std::string_view(course.title.data()) == "HAWAII A";
    // Reproduce the two native task/view matrix layouts. Rotating the camera
    // must leave the earlier viewport and the previously submitted task intact.
    uint8_t* rdram = live.data();
    auto word = [&](uint32_t at) -> int32_t& { return MEM_W(0, static_cast<int32_t>(at)); };
    auto half = [&](uint32_t at) -> int16_t& { return MEM_H(0, static_cast<int32_t>(at)); };
    std::array<uint32_t, 3> banks{};
    const size_t instances = scene.billboard_pivots.size() + scene.actor_joints.size();
    for (size_t i = 0; i < banks.size(); ++i) {
        const uint32_t task = 0x800bf240u + (i == 2 ? 0x7a50u : 0);
        const unsigned camera = i == 1 ? 1 : 0;
        const uint32_t view = task + 0xc0 + camera * 64, cursor = task + 0x400;
        word(0x800a2bfcu) = task;
        word(0x800a39ccu) = cursor;
        half(0x800a2dbeu) = camera;
        std::memset(rdram + (view & 0x1fffffffu), 0, 64);
        half(view + (i == 0 ? 4 : 20)) = i == 2 ? -1 : 1;
        lambo::wdc::billboard_viewport(rdram, true);
        if (uint32_t(word(cursor)) != 0xbc003c06u) return false;
        banks[i] = word(cursor + 4);
        const uint32_t bank = banks[i];
        if (bank < scene_base || uint64_t(bank) + 64 * instances > scene_base + scene_length)
            return false;
        auto value = [&](uint32_t at) { return std::bit_cast<float>(uint32_t(word(at))); };
        if (!scene.billboard_pivots.empty()) {
            if (value(bank) != (i == 0 ? 1 : 0) || value(bank + 32) != (i == 0 ? 0 : i == 1 ? -1 : 1)) return false;
            for (unsigned axis = 0; axis < 3; ++axis)
                if (value(bank + 48 + axis * 4) != float(scene.billboard_pivots[0][axis])) return false;
        }
        uint32_t end = cursor + 8;
        if (!scene.actor_joints.empty()) {
            if (hawaii) {
                half(0x80098768) = half(0x8009876a) = 0;
                half(0x8009876c) = i == 0 ? 0 : 6;
                half(0x8009876e) = i == 0 ? 42 : 40;
            }
            lambo::wdc::draw_actors(rdram, baseline[4].address);
            if (uint32_t(word(end)) != 0x6400002c || word(end + 4) != 1 ||
                uint32_t(word(end + 8)) != 0x06000000 || uint32_t(word(end + 16)) != 0x6400002c ||
                word(end + 20) != 0) return false;
            const uint32_t list = word(end + 12);
            if (i && list != actor_list) return false;
            actor_list = list;
            if (hawaii) {
                // Original first hang-glider root positions at 0.7 and
                // 6 2/3 seconds, from its two first cartridge keyframes.
                const std::array<float, 3> source = i == 0 ? std::array{-478.382f, 44.8566f, 14.5621f}
                                                           : std::array{-462.351f, 172.168f, 28.6678f};
                const std::array target{
                    scene.actor_origin[0] - 100 * source[0] - half(baseline[4].address + 16),
                    scene.actor_origin[1] + 100 * source[2],
                    scene.actor_origin[2] + 100 * source[1] - half(baseline[4].address + 18)};
                const uint32_t translation = bank + uint32_t(scene.billboard_pivots.size()) * 64 + 48;
                for (unsigned axis = 0; axis < 3; ++axis)
                    if (std::abs(value(translation + axis * 4) - target[axis]) > 0.2f) return false;
            }
            end += 24;
            lambo::wdc::draw_actors(rdram, baseline[4].address + 64);
            if (uint32_t(word(0x800a39ccu)) != end) return false;
        }
        lambo::wdc::billboard_viewport(rdram, false);
        if (uint32_t(word(end)) != 0xbc003c06u || word(end + 4) != 0) return false;
        if (!scene.billboard_pivots.empty() && value(banks[0]) != 1) return false;
    }
    return banks[0] != banks[1] && banks[1] != banks[2] && banks[0] != banks[2];
}

// Smallest structurally valid catalog in the old profile-root format.
bool write_legacy_cache(const std::filesystem::path& path) {
    struct RouteOnlyCourse {
        std::array<char, 32> title{};
        std::array<uint8_t, 453 * 32> vertices{};
        std::array<uint8_t, 306 * 8> waypoints{};
        std::array<uint8_t, 16 * 28> grid{};
        std::array<uint8_t, 3200> minimap{};
    };
    auto catalog = std::make_unique<std::array<RouteOnlyCourse, 58>>();
    for (auto& course : *catalog) {
        course.title[0] = 'A';
        for (size_t offset = 23; offset < course.grid.size(); offset += 28) course.grid[offset] = 36;
    }
    constexpr char header[] = {'L', 'A', 'W', 'D', 'C', 1, 0, 0, 0};
    XXH128_canonical_t hash;
    XXH128_canonicalFromHash(&hash, XXH3_128bits_withSeed(catalog.get(), sizeof(*catalog), 0));
    std::ofstream out(path, std::ios::binary);
    out.write(header, sizeof(header));
    out.write(reinterpret_cast<const char*>(&hash), sizeof(hash));
    out.write(reinterpret_cast<const char*>(catalog.get()), sizeof(*catalog));
    out.close();
    return bool(out);
}
}

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    using namespace lambo::wdc;
    const fs::path profile = argv[1];
    fs::create_directories(profile);
    auto check = [](bool condition, const char* message) {
        if (!condition) {
            std::cerr << message << '\n';
            std::exit(1);
        }
    };

    check(scenery_exponent_command(0) == (0xec000000 | 220 << 13), "0% brightness must offset the gamma.");
    check(scenery_exponent_command(0.8) == (0xec000000 | 124 << 13), "80% brightness has an exponent of 1.24.");
    check(scenery_exponent_command(1) == 0xec000000, "100% brightness must need no exponent.");
    check(scenery_exponent_command(std::numeric_limits<double>::quiet_NaN()) == 0xec000000,
          "A brightness that is not a number must leave the colours alone.");

    const std::array<float, 3> keys{1, 2, 4};
    const auto loop = animation_key(keys, 2, 5.5f);
    check(loop.index == 1 && loop.fraction == .25f, "repeat uses the authored first and last times");
    check(animation_key(keys, 3, 0).index == 1, "negative lead-in wraps into the previous cycle");
    check(animation_key(keys, 2, 0).index == 0, "positive-only loops hold their first frame during lead-in");
    check(animation_key(keys, 0, 6).index == 2, "one-shot animation holds its final frame");
    check(wide_scene_coordinates(), "wide scenery vertices and sector translation retain full precision");
    check(surface_colours_follow_road_art(), "collision colours sample the nearest visible road surface");
    check(turn_arrows_follow_imported_road(),
          "imported roads drop Circuit 1's tunnel lamps and sign their own bends");
    const auto legacy = profile / cache_filename;
    const auto cache = profile / "mod_config" / "wdc" / cache_filename;
    fs::remove(legacy);
    fs::remove(cache);
    check(read_profile(profile).state == State::Missing, "empty profile offers import");
    { std::ofstream out(legacy, std::ios::binary); out << "invalid"; }
    check(read_profile(profile).state == State::Invalid && fs::exists(legacy) && !fs::exists(cache),
          "a damaged legacy file stays in place");
    check(write_legacy_cache(legacy), "write the old profile format");
    check(read_profile(profile).state == State::Invalid && fs::exists(legacy),
          "v1 route-only cache requires reimport");
    fs::remove(legacy);
    check(!set_enabled(profile, true).empty(), "missing catalog cannot be enabled");
    check(!prepare(profile, profile / "missing.z64").empty(), "missing ROM is reported");
    const auto wrong = profile / "wrong.z64";
    { std::ofstream out(wrong, std::ios::binary); out << "invalid"; }
    check(!prepare(profile, wrong).empty(), "wrong ROM is rejected");
    check(read_profile(profile).state == State::Missing, "failed imports leave stock selected");
    std::vector<uint8_t> stock(stock_size);
    check(!apply_course(stock.data(), Course{}), "unknown stock context fails closed");
    {
        uint8_t* rdram = stock.data();
        const uint32_t metadata = baseline[1].address + (stations + track_rows) * 32;
        MEM_W(0, static_cast<int32_t>(metadata)) = 0x57444332;
        MEM_W(0, static_cast<int32_t>(metadata + 8 + 24 * 8)) = -6913;
        MEM_W(0, static_cast<int32_t>(0x80098238u)) = static_cast<int32_t>(pre_race_context);
        check(lambo_wdc_row_residual(rdram, baseline[4].address + 24 * 64, 0) == -6913,
              "pre-race grid placement sees the full WDC row origin");
    }

    if (argc < 3) return 0;
    const auto donor = fs::path(argv[2]);
    auto error = prepare(profile, donor, [](unsigned count) { return count < 3; });
    check(!error.empty() && read_profile(profile).state == State::Missing,
          "cancelled preparation publishes nothing");
    unsigned completed = 0;
    error = prepare(profile, donor, [&completed](unsigned count) { completed = count; return true; });
    if (!error.empty()) std::cerr << error << '\n';
    check(error.empty() && completed == course_count, "retry prepares the entire catalog");
    auto result = read_profile(profile);
    check(result.state == State::Enabled && result.catalog, "setup enables a ready catalog");
    check(std::string_view(result.catalog->front().title.data()) == "HAWAII A", "first course");
    check(std::string_view(result.catalog->back().title.data()) == "BLACK FOREST BR", "last course");
    // Les Gets is sunlit snow; Kyoto's road is shaded.
    check(std::string_view((*result.catalog)[6].title.data()) == "LES GETS A" &&
          median_car_light((*result.catalog)[6]) >= 1.0, "sunlit Les Gets lights the car at full strength");
    check(std::string_view((*result.catalog)[48].title.data()) == "KYOTO A" &&
          median_car_light((*result.catalog)[48]) < 0.75, "shaded Kyoto keeps the car dim");
    for (const auto& course : *result.catalog)
        for (const auto& triangle : course.scene.triangles)
            check(triangle.row >= sky_row || !triangle.billboard,
                  "WDC mesh detail parts remain fixed world geometry");
    fs::rename(cache, legacy);
    check(read_profile(profile).state == State::Enabled && fs::exists(cache) && !fs::exists(legacy),
          "current-format catalog migrates from profile root with its selection");
    check(write_legacy_cache(legacy) && read_profile(profile).state == State::Enabled && fs::exists(legacy),
          "active catalog takes precedence over old route-only cache");
    fs::remove(legacy);
    check(set_enabled(profile, false).empty(), "disable saves successfully");
    check(read_profile(profile).state == State::Disabled, "disable persists");
    check(set_enabled(profile, true).empty(), "cached catalog can enable without the ROM");
    check(!prepare(profile, wrong).empty() && read_profile(profile).state == State::Enabled,
          "a failed replacement preserves the existing catalog");
    { std::ofstream out(cache, std::ios::binary | std::ios::app); out << 'x'; }
    check(read_profile(profile).state == State::Invalid, "a damaged cache returns to stock");
    check(prepare(profile, donor).empty(), "a damaged cache can be repaired");

    // Generation 5 caches light every car with Circuit 1's grey road instead
    // of the WDC road beneath it. They must be prepared again, not reused.
    {
        std::fstream cache_io(cache, std::ios::in | std::ios::out | std::ios::binary);
        cache_io.seekp(5);
        cache_io.put(5);
    }
    check(read_profile(profile).state == State::Invalid, "a superseded cache generation requires reimport");
    check(prepare(profile, donor).empty() && read_profile(profile).state == State::Enabled,
          "reimport replaces the superseded cache");
    if (argc < 5) return 0;

    std::ifstream input(argv[3], std::ios::binary);
    check(bool(input.read(reinterpret_cast<char*>(stock.data()), stock.size())), "read stock RDRAM");
    stock.resize(stock_size + scene_capacity);
    auto live = stock;
    // Corrupt a byte at the far end of the vertex allocation, outside the
    // vertices WDC overwrites. The full stock guard must still reject it.
    live[((baseline[1].address - 0x80000000u) + baseline[1].size - 1) ^ 3u] ^= 1;
    const auto changed = live;
    check(!apply_course(live.data(), result.catalog->front()) && live == changed,
          "a full-span fingerprint mismatch makes no writes");
    live = stock;
    check(preview_course(live.data(), &result.catalog->front()), "recognized Circuit 1 map previews");
    check(preview_course(live.data(), nullptr) && live == stock, "stock map restored byte-for-byte");
    std::ofstream output(argv[4]);
    for (const auto& course : *result.catalog) {
        live = stock;
        check(apply_course(live.data(), course), "a verified stock layout accepts the course");
        uint8_t* rdram = live.data();
        for (unsigned i = 0; i < waypoint_count; ++i) {
            const int16_t event = MEM_H(0, static_cast<int32_t>(baseline[3].address + i * 16 + 10));
            check(event != 3 && event != 4, "imported courses never switch cars to Circuit 1's tunnel lamps");
        }
        const int32_t published_context = MEM_W(0, static_cast<int32_t>(0x80098238u));
        MEM_W(0, static_cast<int32_t>(0x80098238u)) = static_cast<int32_t>(pre_race_context);
        for (unsigned row = 0; row < track_rows; ++row) {
            for (unsigned axis = 0; axis < 2; ++axis) {
                const unsigned offset = row * 8 + axis * 4;
                const int32_t expected = static_cast<int32_t>(
                    uint32_t{course.row_residuals[offset]} << 24 | uint32_t{course.row_residuals[offset+1]} << 16 |
                    uint32_t{course.row_residuals[offset+2]} << 8 | course.row_residuals[offset+3]);
                const uint32_t address = baseline[4].address + row * 64;
                check(lambo_wdc_row_residual(live.data(), address, axis) == expected, "CPU sees the full WDC row origin");
                check(lambo_wdc_row_residual(stock.data(), address, axis) == 0, "stock rows retain their native origin");
            }
        }
        MEM_W(0, static_cast<int32_t>(0x80098238u)) = published_context;
        check(lambo_wdc_map_percent(live.data()) == course.map_percent, "live dots follow the WDC outline scale");
        check(lambo_wdc_map_percent(stock.data()) == 100, "stock dots retain their native scale");
        // Native angular culling occasionally rejects pavement under the camera
        // while crossing a row boundary. Check the cyclic neighborhood at row 0.
        auto set_row = [&](uint32_t address, int16_t row) {
            std::memcpy(live.data() + ((address & 0x1fffffffu) ^ 2), &row, sizeof(row));
        };
        set_row(0x800bf1cc, 0);
        for (int16_t row = -1; row <= int(track_rows); ++row) {
            set_row(0x8009869c, row);
            const bool nearby = row >= 0 && row < int(track_rows) && (row <= 2 || row >= int(track_rows) - 2);
            check(bool(lambo_wdc_near_row(live.data())) == nearby, "protect the five nearest imported road rows");
        }
        check(!lambo_wdc_near_row(stock.data()), "stock near-row culling is unchanged");
        auto guest_float = [&](uint32_t address) {
            float value;
            std::memcpy(&value, live.data() + (address & 0x1fffffffu), sizeof(value));
            return value;
        };
        for (unsigned box = 0; box < 3; ++box) {
            const uint32_t waypoint = baseline[3].address + (277 + box * 3) * 16;
            const uint32_t pose = 0x801e9ecc + box * 16;
            const float dx = guest_float(pose) - 100 * guest_float(waypoint);
            const float dz = guest_float(pose + 8) - 100 * guest_float(waypoint + 4);
            check(std::hypot(dx, dz) < 2000, "pit service pose follows the imported pit lane");
            check(std::isfinite(guest_float(pose + 4)) && std::isfinite(guest_float(pose + 12)),
                  "pit box has a floor and heading");
        }
        uint32_t actor_list = 0;
        const size_t instances = course.scene.billboard_pivots.size() + course.scene.actor_joints.size();
        if (instances)
            check(instance_camera_buffers(live, course, actor_list), "WDC instances follow donor poses in per-camera task buffers");
        uint64_t hash = 0xcbf29ce484222325ULL;
        auto guest_word = [&](uint32_t address) -> uint32_t {
            uint32_t value;
            std::memcpy(&value, live.data() + (address & 0x1fffffffu), sizeof(value));
            return value;
        };
        // The real start-light material must change across the two guest phases.
        auto texture_addresses = [&]() {
            std::vector<uint32_t> result;
            for (const auto& span : baseline) {
                if (span.kind != 5) continue;
                for (uint32_t pc = guest_word(span.address + 20);
                     pc + 8 <= scene_base + scene_length; pc += 8) {
                    const uint32_t cmd = guest_word(pc);
                    if (cmd == 0xb8000000) break;
                    if (cmd == 0x64000030 || cmd == 0x64000031) pc += 8;
                    if ((cmd >> 24) == 0xfd) result.push_back(guest_word(pc + 4));
                }
            }
            return result;
        };
        const gpr ram_base = static_cast<int32_t>(0x80000000u);
        MEM_H(0xce6ac, ram_base) = 8;
        MEM_H(0xce6b0, ram_base) = 2;
        MEM_H(0xce7c4, ram_base) = 0;
        publish_course_task(rdram, 0xbf400);
        check(take_course_task(rdram, 0xbf400, 0.6), "WDC countdown task");
        const auto before_go = texture_addresses();
        MEM_H(0xce6b0, ram_base) = 3;
        publish_course_task(rdram, 0xc6e50);
        check(take_course_task(rdram, 0xc6e50, 0.6), "WDC race task");
        check(before_go != texture_addresses(), "start gantry selects its race frame at GO");
        size_t drawn = 0;
        auto check_list = [&](uint32_t pc) {
            for (;;) {
                check(pc >= scene_base && pc + 8 <= scene_base + scene_length,
                      "scene command inside the reserved arena");
                const uint32_t command = guest_word(pc);
                const unsigned op = command >> 24;
                const uint32_t arg = guest_word(pc + 4);
                if (op == 0xb8) break;
                if (op == 0x04 || op == 0xfd)
                    check(arg >= scene_base && arg < scene_base + scene_length, "vertex or image address inside scene arena");
                if (command == 0x64000030) {
                    check(pc + 16 <= scene_base + scene_length, "matrix command payload in range");
                    const uint32_t matrix = guest_word(pc + 12);
                    if ((matrix >> 24) == 0x0f) {
                        const uint32_t offset = matrix & 0xffffff;
                        check(offset % 64 == 0 && offset / 64 < instances,
                              "matrix addresses a donor billboard or actor joint");
                    } else {
                        check(matrix >= scene_base && matrix + 64 <= scene_base + scene_length,
                              "row matrix inside scene arena");
                    }
                    pc += 8;
                }
                if (command == 0x64000031) {
                    check(pc + 16 <= scene_base + scene_length, "extended position command payload in range");
                    if (arg) {
                        const uint32_t positions = guest_word(pc + 8);
                        const uint32_t vertices = guest_word(pc + 12);
                        check(positions >= scene_base && positions < scene_base + scene_length &&
                              vertices >= scene_base && vertices < scene_base + scene_length,
                              "extended vertex addresses inside scene arena");
                    }
                    pc += 8;
                }
                if (op == 0xbf) ++drawn;
                pc += 8;
            }
        };
        check_list(active_sky(live.data()));
        if (!course.scene.actor_joints.empty()) check_list(actor_list);
        for (const auto& span : baseline) {
            if (span.kind == 5) {
                check(guest_word(span.address + 16) == 0x06000000, "road sector calls its scene list");
                uint32_t pc = guest_word(span.address + 20);
                check_list(pc);
                continue;
            }
            // The built-in importer also keeps its catalog marker and the stock
            // map in the spare vertex tail; the reference leaves Circuit 1 there.
            constexpr unsigned bookkeeping = (stations + track_rows) * 32 + 8 + track_rows * 8;
            for (unsigned i = 0; i < span.size; ++i) {
                // Only the built-in importer has WDC scenery to colour the road.
                const bool colour = span.kind == 1 && i < (stations + track_rows) * 32 && i % 16 >= 12;
                const bool native_only = span.kind == 1 && i >= bookkeeping && i < bookkeeping + 8 + map_size;
                const auto& source = native_only ? stock : live;
                const auto value = colour ? uint8_t{0} : source[((span.address - 0x80000000u) + i) ^ 3u];
                hash = (hash ^ value) * 0x100000001b3ULL;
            }
        }
        check(!course.scene.textures.empty() && drawn == course.scene.triangles.size() && drawn > 0,
              "all imported triangles are reachable in textured scene lists");
        output << course.title.data() << '\t' << std::hex << hash << '\n';
    }
    check(bool(output), "write applied track hashes");
    return 0;
}
