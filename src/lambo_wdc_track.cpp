#include "lambo_wdc_track.h"
#include "lambo_wdc_scene_lists.h"
#include "lambo_log.h"
#include "lambo_track.h"

#include "recomp.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

extern "C" void func_8004CCB4(uint8_t*, recomp_context*);

namespace lambo::wdc {
namespace {

constexpr uint32_t context_pointer = LAMBO_GUEST_TRACK_HEADER_ADDR;
constexpr uint32_t circuit_context = 0x80251800;
constexpr uint32_t resident_map_pointer = 0x801265b0;
constexpr uint32_t current_circuit = 0x800ce794;
constexpr uint32_t players_address = 0x800ce6a4;
constexpr uint32_t mode_address = 0x800ce6b4;
constexpr uint32_t cursor_address = 0x800ce6c0;
constexpr int rows = 25;

struct Span {
    int kind;
    int row;
    uint32_t address;
    unsigned size;
    uint64_t hash;
};
constexpr Span baseline[]{
#include "lambo_wdc_baseline.inc"
};
// DMA at 0x8000602C reinstalls the stock pit overlay on every track load.
constexpr Span pit_boxes{10, 0, 0x801e9ecc, 48, 0x9f3024c104501314ULL};
constexpr Span map = baseline[std::size(baseline) - 1];
static_assert(map.kind == 9 && map.size == map_size);

// The spare end of Circuit 1's verified vertex allocation persists in game
// savestates. Tag it only during successful installation so contacts can
// resolve row origins even after a savestate restores another WDC layout.
constexpr uint32_t geometry_metadata = baseline[1].address + (stations + track_rows) * 32;
constexpr uint32_t geometry_magic = 0x57444332;
constexpr uint32_t catalog_marker = geometry_metadata + 8 + track_rows * 8;
constexpr uint32_t catalog_magic = 0x57444333;
constexpr uint32_t stock_map_backup = catalog_marker + 8;
static_assert((stations + track_rows) * 32 + 8 + track_rows * 8 + 8 + map_size < baseline[1].size);

// The resident map outlives races. These are game-thread-owned. The catalog
// is installed by the startup callback before the game thread starts.
std::unique_ptr<const Catalog> catalog;
int selection = 0;
int selected_mode = -1;
const Course* active_map = nullptr;
uint32_t sky_list = 0;
std::shared_ptr<const AnimatedImages> active_images;
std::shared_ptr<const std::vector<uint32_t>> active_exponents;
uint32_t billboard_matrices = 0;
std::vector<std::array<int32_t, 3>> billboard_pivots;
bool billboard_segment_active = false;
uint32_t actor_list = 0, actor_matrices = 0;
using Matrix = std::array<float, 16>;
std::vector<ActorJoint> actor_joints;
std::vector<Matrix> joint_world;
std::array<float, 3> actor_origin;
std::array<uint8_t, map_size> stock_map;
std::atomic<bool> baseline_warning{false};
bool reported_mismatch = false;

uint8_t& byte(uint8_t* rdram, uint32_t address) {
    return rdram[(address - 0x80000000u) ^ 3u];
}
uint32_t word(uint8_t* rdram, uint32_t address) { return MEM_W(0, static_cast<int32_t>(address)); }
int16_t& half(uint8_t* rdram, uint32_t address) { return MEM_H(0, static_cast<int32_t>(address)); }
float race_seconds(uint8_t* rdram) {
    return half(rdram, 0x80098768) * 3600.f + half(rdram, 0x8009876a) * 60.f +
           half(rdram, 0x8009876c) + half(rdram, 0x8009876e) / 60.f;
}
void put_word(uint8_t* rdram, uint32_t address, uint32_t value) { MEM_W(0, static_cast<int32_t>(address)) = value; }

void write(uint8_t* rdram, uint32_t address, std::span<const uint8_t> bytes) {
    for (uint8_t value : bytes) byte(rdram, address++) = value;
}
bool matches(uint8_t* rdram, const Span& span) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (unsigned i = 0; i < span.size; ++i) hash = (hash ^ byte(rdram, span.address + i)) * 0x100000001b3ULL;
    return hash == span.hash;
}

int boundary(int row) { return (row * stations + rows / 2) / rows; }
int nearest_anchor(int start, int end, int index) {
    return start + ((end - start) * index + 7) / 15;
}

bool is_eligible(uint8_t* rdram) {
    const int mode = half(rdram, mode_address);
    const int players = half(rdram, players_address);
    return (mode == 0 && players == 1) || (mode == 2 && players >= 1 && players <= 4);
}
void update_mode(uint8_t* rdram) {
    const int mode = half(rdram, mode_address);
    if (mode != selected_mode) {
        selected_mode = mode;
        selection = 0;
    }
}
const Course* selected(uint8_t* rdram) {
    update_mode(rdram);
    if (is_eligible(rdram) && half(rdram, cursor_address) == 0 && selection) return &(*catalog)[selection - 1];
    return nullptr;
}

void warn_baseline() {
    if (!reported_mismatch) {
        reported_mismatch = true;
        baseline_warning.store(true, std::memory_order_release);
        LAMBO_LOG_WARN("wdc", "Circuit 1 fingerprint mismatch; using the stock circuit\n");
    }
}

// Grid placement queries collision before the loader publishes circuit_context.
// The metadata tag lives in Circuit 1's reloaded vertex span, so the tag and
// circuit number are the phase invariant rather than the not-yet-final pointer.
bool imported_geometry(uint8_t* rdram) {
    return word(rdram, geometry_metadata) == geometry_magic && half(rdram, current_circuit) == 0;
}

bool logical_match(uint8_t* rdram, uint32_t address, std::span<const uint8_t> bytes) {
    for (size_t i = 0; i < bytes.size(); ++i)
        if (byte(rdram, address + i) != bytes[i]) return false;
    return true;
}

bool matches_imported_course(uint8_t* rdram, const Course& course) {
    if (word(rdram, geometry_metadata + 4) != course.map_percent ||
        !logical_match(rdram, geometry_metadata + 8, course.row_residuals) ||
        !logical_match(rdram, baseline[1].address, course.vertices)) return false;
    for (unsigned row = 0; row < track_rows; ++row)
        if (!logical_match(rdram, baseline[4].address + row * 64 + 16,
                           std::span(course.row_origins).subspan(row * 4, 4))) return false;
    for (unsigned i = 0; i < waypoint_count; ++i)
        if (!logical_match(rdram, baseline[3].address + i * 16,
                           std::span(course.waypoints).subspan(i * 8, 8))) return false;
    return true;
}

const Course* identify_imported_course(uint8_t* rdram, bool& marked) {
    marked = false;
    if (!catalog || !imported_geometry(rdram)) return nullptr;
    if (word(rdram, catalog_marker) == catalog_magic) {
        const uint32_t index = word(rdram, catalog_marker + 4);
        if (index < catalog->size() && matches_imported_course(rdram, (*catalog)[index])) {
            marked = true;
            return &(*catalog)[index];
        }
    }
    for (const Course& course : *catalog)
        if (matches_imported_course(rdram, course)) return &course;
    return nullptr;
}

void install_pit_boxes(uint8_t* rdram) {
    auto waypoint = [&](unsigned index, unsigned axis) {
        return 100.0f * std::bit_cast<float>(word(rdram, baseline[3].address + index * 16 + axis * 4));
    };
    for (unsigned box = 0; box < 3; ++box) {
        // Circuit 1's service boxes sit beside pit waypoints 277, 280, 283.
        // Project the equivalent imported waypoint onto its banked cross-section.
        const unsigned wp = 277 + 3 * box;
        const double fraction = (216 + (wp - 250) * 34.0 / 33) / 250;
        const int station = std::lround(fraction * stations) % stations;
        int row = 0;
        while (boundary(row + 1) <= station) ++row;
        const uint32_t pair = baseline[1].address + (station + row) * 32;
        const uint32_t origin = baseline[4].address + row * 64 + 16;
        const uint32_t residual = geometry_metadata + 8 + row * 8;
        const float x = int32_t(word(rdram, residual)) + half(rdram, origin) + half(rdram, pair);
        const float z = int32_t(word(rdram, residual + 4)) + half(rdram, origin + 2) + half(rdram, pair + 4);
        const float dx = half(rdram, pair + 16) - half(rdram, pair);
        const float dz = half(rdram, pair + 20) - half(rdram, pair + 4);
        const float t = std::clamp(((waypoint(wp, 0) - x) * dx + (waypoint(wp, 1) - z) * dz) /
                                   (dx * dx + dz * dz), 0.1f, 0.9f);
        // A service pose uses the same one-thousand-centimeter vertical datum
        // as the vehicle physics. Stock boxes read 1801 over an 802 cm surface.
        const float y = 1000 + std::lerp(float(half(rdram, pair + 2)), float(half(rdram, pair + 18)), t);
        const float yaw = std::atan2(waypoint(wp + 1, 0) - waypoint(wp - 1, 0),
                                     waypoint(wp + 1, 1) - waypoint(wp - 1, 1));
        const std::array<float, 4> pose{x + t * dx, y, z + t * dz, yaw};
        for (unsigned axis = 0; axis < pose.size(); ++axis)
            put_word(rdram, pit_boxes.address + box * 16 + axis * 4, std::bit_cast<uint32_t>(pose[axis]));
    }
}

// Enter extended addressing for this row and restore segmented addressing on return.
void replace_road_list(uint8_t* rdram, const Span& span, uint32_t list) {
    const std::array<uint32_t, 10> wrapper{
        0x00525464, 0x10000064, // gEXEnable (F3DEX v1)
        0x6400002c, 1,          // gEXSetRDRAMExtended
        0x06000000, list,
        0x6400002c, 0,
        0xb8000000, 0,
    };
    for (unsigned i = 0; i < wrapper.size(); ++i) put_word(rdram, span.address + i * 4, wrapper[i]);
}

void clear_scene_state() {
    active_images.reset();
    active_exponents.reset();
    sky_list = 0;
    billboard_matrices = 0;
    billboard_pivots.clear();
    billboard_segment_active = false;
    actor_list = 0;
    actor_matrices = 0;
    actor_joints.clear();
    joint_world.clear();
    actor_origin = {};
}

void activate_scene(const Course& course, SceneLists& lists) {
    active_images = std::make_shared<AnimatedImages>(std::move(lists.animations));
    active_exponents = std::make_shared<std::vector<uint32_t>>(std::move(lists.exponents));
    sky_list = lists.rows[sky_row];
    billboard_matrices = lists.billboard_matrices;
    billboard_pivots = course.scene.billboard_pivots;
    billboard_segment_active = false;
    actor_list = lists.rows[actors_row];
    actor_matrices = 0;
    actor_joints = course.scene.actor_joints;
    joint_world.resize(actor_joints.size());
    actor_origin = course.scene.actor_origin;
}

void retire_scene_lists(uint8_t* rdram) {
    for (const auto& span : baseline)
        if (span.kind == 5) put_word(rdram, span.address, 0xb8000000);
}

// The importer lays the main loop on the first 250 waypoints; the pit lane follows.
constexpr unsigned main_waypoints = 250;
using Point2 = std::array<double, 2>;

int16_t& waypoint_event(uint8_t* rdram, unsigned i) { return half(rdram, baseline[3].address + i * 16 + 10); }
Point2 waypoint_position(uint8_t* rdram, unsigned i) {
    const uint32_t address = baseline[3].address + i * 16;
    return {std::bit_cast<float>(word(rdram, address)), std::bit_cast<float>(word(rdram, address + 4))};
}
bool is_turn_arrow(int16_t event) { return event >= 20 && event <= 25; }

struct TurnArrow {
    unsigned waypoint;
    int16_t event;
};

// USA 0x8002A294 shows event - 20 as the turn arrow for 45 frames. Icons 0..2
// are gentle, medium and sharp right-hand bends; 0x80058048 mirrors them for
// 3..5, the left-hand bends. A positive change in atan2(dx, dz) turns left.
// The thresholds reproduce 107 of the 149 bends on the six stock circuits;
// see docs/wdc-tracks.md.
std::vector<TurnArrow> turn_arrows(const std::array<Point2, main_waypoints>& loop) {
    constexpr double spacing = 2, window = 20, bend_curvature = 1.0 / 250, merge_gap = 10;
    constexpr double signed_degrees = 35, medium_degrees = 64, sharp_degrees = 120, sharp_radius = 26;
    constexpr double lead = 46;
    const auto distance = [](Point2 a, Point2 b) { return std::hypot(b[0] - a[0], b[1] - a[1]); };
    const auto heading = [](Point2 a, Point2 b) { return std::atan2(b[0] - a[0], b[1] - a[1]); };

    std::array<double, main_waypoints + 1> along{};
    for (unsigned i = 0; i < main_waypoints; ++i)
        along[i + 1] = along[i] + distance(loop[i], loop[(i + 1) % main_waypoints]);
    const double length = along.back();
    if (!std::isfinite(length)) return {};
    const size_t count = static_cast<size_t>(length / spacing);
    const size_t half_window = static_cast<size_t>(std::lround(window / spacing));
    if (count <= 2 * half_window) return {};
    const double step = length / count;

    std::vector<Point2> points(count);
    for (size_t k = 0, segment = 0; k < count; ++k) {
        const double s = k * step;
        while (along[segment + 1] < s) ++segment;
        const double span = along[segment + 1] - along[segment];
        const double t = span > 0 ? (s - along[segment]) / span : 0;
        const Point2 a = loop[segment], b = loop[(segment + 1) % main_waypoints];
        points[k] = {a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])};
    }
    std::vector<double> curvature(count);
    for (size_t i = 0; i < count; ++i) {
        const Point2 a = points[(i + count - half_window) % count], b = points[i], c = points[(i + half_window) % count];
        const double turn = std::remainder(heading(b, c) - heading(a, b), 2 * std::numbers::pi);
        curvature[i] = turn / ((distance(a, b) + distance(b, c)) / 2);
    }
    const auto side = [&](size_t i) {
        return curvature[i] > bend_curvature ? 1 : curvature[i] < -bend_curvature ? -1 : 0;
    };

    // Start on a straight so no bend straddles the wrap.
    size_t origin = 0;
    while (origin < count && side(origin)) ++origin;
    if (origin == count) return {};
    struct Run { int side; size_t begin, end; };
    std::vector<Run> runs;
    for (size_t i = 0; i < count;) {
        const int s = side((origin + i) % count);
        if (!s) { ++i; continue; }
        const size_t begin = i;
        while (i < count && side((origin + i) % count) == s) ++i;
        if (!runs.empty() && runs.back().side == s && (begin - runs.back().end) * step < merge_gap)
            runs.back().end = i;
        else
            runs.push_back({s, begin, i});
    }

    std::vector<TurnArrow> signs;
    for (const auto& run : runs) {
        double turn = 0, peak = 0;
        for (size_t i = run.begin; i < run.end; ++i) {
            turn += curvature[(origin + i) % count] * step;
            peak = std::max(peak, std::abs(curvature[(origin + i) % count]));
        }
        const double degrees = std::abs(turn) * 180 / std::numbers::pi;
        if (degrees < signed_degrees) continue;
        const int severity = degrees >= sharp_degrees || (degrees >= medium_degrees && peak >= 1 / sharp_radius) ? 2 :
                             degrees >= medium_degrees ? 1 : 0;
        const double target = ((origin + run.begin) % count) * step - lead;
        unsigned waypoint = 0;
        double best = length;
        for (unsigned i = 0; i < main_waypoints; ++i) {
            const double gap = std::abs(std::remainder(along[i] - target, length));
            if (gap < best) best = gap, waypoint = i;
        }
        signs.push_back({waypoint, static_cast<int16_t>((run.side > 0 ? 23 : 20) + severity)});
    }
    return signs;
}

} // namespace

std::vector<std::string> course_titles() {
    std::vector<std::string> titles;
    if (!catalog) return titles;
    for (const Course& course : *catalog)
        titles.emplace_back(course.title.data(), std::find(course.title.begin(), course.title.end(), '\0'));
    return titles;
}

void set_runtime_catalog(std::unique_ptr<Catalog> next) {
    reset_scene_memory();
    clear_scene_state();
    catalog = std::move(next);
    selection = 0;
    selected_mode = -1;
    active_map = nullptr;
    reported_mismatch = false;
    baseline_warning.store(false, std::memory_order_release);
}

bool take_baseline_warning() {
    return baseline_warning.exchange(false, std::memory_order_acq_rel);
}

bool preview_course(uint8_t* rdram, const Course* course) {
    if (word(rdram, resident_map_pointer) != map.address) {
        active_map = nullptr;
        return false;
    }
    if (active_map) {
        bool still_ours = true;
        for (size_t i = 0; i < map.size; ++i) still_ours &= byte(rdram, map.address + i) == active_map->minimap[i];
        if (still_ours && active_map == course) return true;
        if (still_ours) write(rdram, map.address, stock_map);
        active_map = nullptr;
    }
    if (!course) return true;
    if (!matches(rdram, map)) return false;
    for (size_t i = 0; i < stock_map.size(); ++i) stock_map[i] = byte(rdram, map.address + i);
    write(rdram, map.address, course->minimap);
    active_map = course;
    return true;
}

static bool install_course(uint8_t* rdram, const Course& course, int catalog_index) {
    // The USA loader publishes these pointers immediately before this hook.
    // Check the map pointer, context and every full logical big-endian span
    // before modifying any replacement bytes. See docs/wdc-tracks.md.
    if (word(rdram, context_pointer) != circuit_context || half(rdram, current_circuit) != 0 ||
        word(rdram, resident_map_pointer) != map.address || !matches(rdram, pit_boxes)) return false;
    for (int field = 0; field < 5; ++field) {
        constexpr std::array<int, 5> order{4, 0, 3, 2, 1};
        if (word(rdram, circuit_context + field * 4) != baseline[order[field]].address) return false;
    }
    for (const auto& span : baseline) {
        if (!matches(rdram, span)) return false;
        if (span.kind == 5 && span.size < 40) return false;
    }

    // Keep empty stock slots, immutable event fields and the spare vertex
    // tail. Build every triangle with the same edge orientation as Track Lab.
    const Span collision = baseline[2];
    std::array<int16_t, 2 * stations> slots;
    size_t slot_count = 0;
    for (unsigned i = 0; i < collision.size / 16; ++i) {
        const uint32_t address = collision.address + i * 16;
        if (!(word(rdram, address) | word(rdram, address + 4) | word(rdram, address + 8) | word(rdram, address + 12))) continue;
        if (slot_count == slots.size()) return false;
        slots[slot_count++] = static_cast<int16_t>(i);
    }
    if (slot_count != slots.size()) return false;
    // Check cache-controlled indices before beginning the write transaction.
    for (unsigned i = 0; i < spawn_count; ++i) {
        const unsigned offset = i * 28 + 16;
        if (course.grid[offset] || course.grid[offset + 1] ||
            (unsigned(course.grid[offset + 2]) << 8 | course.grid[offset + 3]) >= slots.size()) return false;
    }

    SceneLists lists;
    if (!lists.install(rdram, course)) return false;

    for (const auto& span : baseline) {
        const uint32_t address = span.address;
        switch (span.kind) {
        case 0:
            for (int row = 0; row < rows; ++row) {
                constexpr std::array<int, 8> offsets{1, 2, 3, 4, -1, -2, -3, -4};
                for (int i = 0; i < 10; ++i)
                    half(rdram, address + row * 20 + i * 2) = i < 8 ? (rows + row + offsets[i]) % rows : -1;
            }
            break;
        case 1:
            write(rdram, address, course.vertices);
            put_word(rdram, geometry_metadata, geometry_magic);
            put_word(rdram, geometry_metadata + 4, course.map_percent);
            write(rdram, geometry_metadata + 8, course.row_residuals);
            if (catalog_index >= 0) {
                put_word(rdram, catalog_marker, catalog_magic);
                put_word(rdram, catalog_marker + 4, static_cast<uint32_t>(catalog_index));
            } else {
                put_word(rdram, catalog_marker, 0);
                put_word(rdram, catalog_marker + 4, 0);
            }
            break;
        case 2:
            for (int row = 0; row < rows; ++row) {
                for (int i = boundary(row); i < boundary(row + 1); ++i) {
                    const int a = 2 * i, b = a + 1, c = (a + 2) % slots.size();
                    const int v = 2 * (i + row);
                    const int previous = (a + slots.size() - 1) % slots.size();
                    const std::array<int, 8> first{v, v+1, v+2, slots[previous], slots[b], -1, row, 0};
                    const std::array<int, 8> second{v+1, v+3, v+2, -1, slots[c], slots[a], row, 0};
                    for (unsigned field = 0; field < first.size(); ++field) {
                        half(rdram, address + slots[a] * 16 + field * 2) = first[field];
                        half(rdram, address + slots[b] * 16 + field * 2) = second[field];
                    }
                }
            }
            break;
        case 3:
            for (unsigned i = 0; i < waypoint_count; ++i)
                write(rdram, address + i * 16, std::span(course.waypoints).subspan(i * 8, 8));
            rewrite_waypoint_events(rdram);
            break;
        case 4:
            for (int row = 0; row < rows; ++row) {
                write(rdram, address + row * 64 + 16, std::span(course.row_origins).subspan(row * 4, 4));
                for (int i = 0; i < 16; ++i)
                    half(rdram, address + row * 64 + 32 + i * 2) = 2 * (row + nearest_anchor(boundary(row), boundary(row + 1), i));
            }
            break;
        case 5:
            replace_road_list(rdram, span, lists.rows[span.row]);
            break;
        case 6:
        case 7:
            put_word(rdram, address, 0xb8000000);
            for (unsigned i = 4; i < span.size; i += 4) put_word(rdram, address + i, 0);
            break;
        case 8:
            write(rdram, address, course.grid);
            for (unsigned i = 0; i < spawn_count; ++i) {
                const uint32_t seed_address = address + i * 28 + 16;
                put_word(rdram, seed_address, slots[word(rdram, seed_address)]);
            }
            break;
        case 9:
            for (size_t i = 0; i < stock_map.size(); ++i) stock_map[i] = byte(rdram, address + i);
            write(rdram, stock_map_backup, stock_map);
            write(rdram, address, course.minimap);
            active_map = &course;
            break;
        }
    }
    install_pit_boxes(rdram);
    activate_scene(course, lists);
    return true;
}

void rewrite_waypoint_events(uint8_t* rdram) {
    // USA 0x80028380 lights cars with Circuit 1's tunnel lamps between
    // waypoints whose event is 3 (entry) and 4 (exit).
    for (unsigned i = 0; i < waypoint_count; ++i) {
        int16_t& event = waypoint_event(rdram, i);
        if (event == 3 || event == 4 || is_turn_arrow(event)) event = 0;
    }
    std::array<Point2, main_waypoints> loop;
    for (unsigned i = 0; i < main_waypoints; ++i) loop[i] = waypoint_position(rdram, i);
    for (const auto& sign : turn_arrows(loop)) {
        // Lap, pit and checkpoint events keep their waypoints.
        for (int offset : {0, -1, 1, -2, 2}) {
            const unsigned waypoint = (sign.waypoint + main_waypoints + offset) % main_waypoints;
            if (waypoint_event(rdram, waypoint)) continue;
            waypoint_event(rdram, waypoint) = sign.event;
            // The pit lane runs a few metres beside the main loop.
            const Point2 here = loop[waypoint];
            unsigned nearest = waypoint_count;
            double best = 20;
            for (unsigned pit = main_waypoints; pit < waypoint_count; ++pit) {
                const Point2 there = waypoint_position(rdram, pit);
                const double gap = std::hypot(there[0] - here[0], there[1] - here[1]);
                if (gap < best) best = gap, nearest = pit;
            }
            if (nearest < waypoint_count && !waypoint_event(rdram, nearest)) waypoint_event(rdram, nearest) = sign.event;
            break;
        }
    }
}

bool apply_course(uint8_t* rdram, const Course& course) {
    return install_course(rdram, course, -1);
}

bool course_installed(uint8_t* rdram) {
    // The native loader restores this list when returning to stock courses.
    return word(rdram, context_pointer) == circuit_context &&
        word(rdram, baseline[5].address) == 0x00525464;
}

std::string installed_title(uint8_t* rdram) {
    if (!catalog || !selection || !course_installed(rdram)) return {};
    return course_titles()[std::size_t(selection - 1)];
}

uint32_t active_sky(uint8_t* rdram) { return course_installed(rdram) ? sky_list : 0; }

void billboard_viewport(uint8_t* rdram, bool begin) {
    if (begin ? (billboard_pivots.empty() && actor_joints.empty()) || !active_sky(rdram) : !billboard_segment_active) return;
    constexpr uint32_t first_task = 0x800bf240, stride = 0x7a50, cursor_address = 0x800a39cc;
    const uint32_t task = word(rdram, 0x800a2bfc), cursor = word(rdram, cursor_address);
    if ((task != first_task && task != first_task + stride) || cursor < task + 0x1c0 ||
        cursor > task + 0x79c0 - 16 || (cursor & 7)) return;
    uint32_t segment = 0;
    if (begin) {
        const int camera = half(rdram, 0x800a2dbe);
        if (camera < 0 || camera >= 4) return;
        const uint32_t view = task + 0xc0 + 64 * camera;
        auto component = [&](int index) -> float {
            return half(rdram, view + 2*index) + uint16_t(half(rdram, view + 32 + 2*index)) / 65536.0f;
        };
        // guLookAt's third column points back towards the camera. Reflect X
        // when converting WDC's normalized planar heading (0x8001A8E8).
        float cosine = component(2), sine = -component(10);
        const float length = std::hypot(cosine, sine);
        if (length > 0.00001f) { cosine /= length; sine /= length; }
        else { cosine = 1; sine = 0; }
        const size_t buffer = 4 * ((task - first_task) / stride) + camera;
        segment = billboard_matrices + static_cast<uint32_t>(buffer * (billboard_pivots.size() + actor_joints.size()) * 64);
        actor_matrices = segment + static_cast<uint32_t>(billboard_pivots.size() * 64);
        auto* dst = rdram + (segment - 0x80000000u);
        for (const auto& p : billboard_pivots) {
            const std::array<float, 16> matrix{cosine,0,-sine,0, 0,1,0,0, sine,0,cosine,0,
                                                float(p[0]),float(p[1]),float(p[2]),1};
            std::memcpy(dst, matrix.data(), sizeof(matrix));
            dst += sizeof(matrix);
        }
    }
    // Segment 15 exists only for this WDC world pass. Extended matrices in
    // the shared sector lists address the current view's fenced instance bank.
    put_word(rdram, cursor, 0xbc003c06);
    put_word(rdram, cursor + 4, segment);
    put_word(rdram, cursor_address, cursor + 8);
    billboard_segment_active = begin;
}

// WDC 0x80013CC4 scales the vertices, adds the local offset and applies
// its XYZ Euler rotation, followed by the joint's position in its parent.
static Matrix joint_matrix(const ActorPose& p) {
    const float sx = std::sin(p[3]), cx = std::cos(p[3]), sy = std::sin(p[4]), cy = std::cos(p[4]);
    const float sz = std::sin(p[5]), cz = std::cos(p[5]);
    Matrix m{cy*cz,cy*sz,-sy,0, sx*sy*cz-cx*sz,sx*sy*sz+cx*cz,sx*cy,0,
             cx*sy*cz+sx*sz,cx*sy*sz-sx*cz,cx*cy,0, 0,0,0,1};
    for (unsigned j = 0; j < 3; ++j) {
        m[12+j] = p[j] + p[6]*m[j] + p[7]*m[4+j] + p[8]*m[8+j];
        for (unsigned i = 0; i < 3; ++i) m[4*i+j] *= p[9];
    }
    return m;
}

void draw_actors(uint8_t* rdram, uint32_t segment) {
    if (!actor_matrices || actor_joints.empty() || !billboard_segment_active) return;
    const uint32_t row = segment - baseline[4].address;
    if (row >= track_rows * 64 || row % 64) return;
    constexpr uint32_t cursor_address = 0x800a39cc;
    const uint32_t cursor = word(rdram, cursor_address), task = word(rdram, 0x800a2bfc);
    if ((cursor & 7) || cursor < task + 0x1c0 || cursor > task + 0x79c0 - 32) return;
    const float time = race_seconds(rdram);
    auto* dst = rdram + (actor_matrices - 0x80000000u);
    for (size_t i = 0; i < actor_joints.size(); ++i) {
        const auto& joint = actor_joints[i];
        auto pose = joint.pose;
        if (!joint.keys.empty()) {
            const auto key = animation_key(joint.times, joint.flags, time);
            pose = joint.keys[key.index];
            if (key.fraction) {
                const auto& next = joint.keys[key.index + 1];
                for (size_t c = 0; c < pose.size(); ++c) pose[c] = std::lerp(pose[c], next[c], key.fraction);
            }
        }
        const Matrix local = joint_matrix(pose);
        Matrix& world = joint_world[i];
        world = local;
        if (joint.parent >= 0) {
            const auto& parent = joint_world[joint.parent];
            for (size_t a = 0; a < 4; ++a)
                for (size_t b = 0; b < 4; ++b)
                    world[4*a+b] = local[4*a]*parent[b] + local[4*a+1]*parent[4+b] +
                                   local[4*a+2]*parent[8+b] + local[4*a+3]*parent[12+b];
        }
        Matrix target{};
        for (size_t a = 0; a < 4; ++a) {
            const float scale = a == 3 ? 100.f : 100.f/32;
            target[4*a] = -scale * world[4*a];
            target[4*a+1] = scale * world[4*a+2];
            target[4*a+2] = scale * world[4*a+1];
        }
        target[12] += actor_origin[0] - half(rdram, segment+16);
        target[13] += actor_origin[1];
        target[14] += actor_origin[2] - half(rdram, segment+18);
        target[15] = 1;
        std::memcpy(dst, target.data(), sizeof(target));
        dst += sizeof(target);
    }
    // The original caller has pushed the native row translation. Use that
    // same world pass once per viewport, including actors which move across
    // sectors. The next row starts with its own original render state.
    put_word(rdram, cursor, 0x6400002c); put_word(rdram, cursor+4, 1);
    put_word(rdram, cursor+8, 0x06000000); put_word(rdram, cursor+12, actor_list);
    put_word(rdram, cursor+16, 0x6400002c); put_word(rdram, cursor+20, 0);
    put_word(rdram, cursor_address, cursor+24);
    actor_matrices = 0;
}

namespace {
// The scheduler fences reuse of the two graphics tasks. The game thread
// publishes the course identity alongside each root before submission.
struct CourseTask {
    std::atomic_bool ready{};
    std::shared_ptr<const AnimatedImages> images;
    std::shared_ptr<const std::vector<uint32_t>> exponents;
    float elapsed{}, countdown{};
    bool driving{};
};
std::array<CourseTask, 2> course_tasks{};
int task_slot(uint32_t root) {
    switch (root & 0x1fffffff) {
    case 0xbf400: return 0;
    case 0xc6e50: return 1;
    default: return -1;
    }
}
}

void publish_course_task(uint8_t* rdram, uint32_t root) {
    const int slot = task_slot(root);
    if (slot < 0) return;
    auto& task = course_tasks[slot];
    const bool active = half(rdram, 0x800ce6ac) == 8 && active_sky(rdram);
    if (active) {
        task.images = active_images;
        task.exponents = active_exponents;
        task.driving = half(rdram, 0x800ce6b0) >= 3;
        task.countdown = std::clamp(half(rdram, 0x800ce7c4) / 250.f, 0.f, 1.f);
        task.elapsed = race_seconds(rdram);
    }
    task.ready.store(active, std::memory_order_release);
}

bool take_course_task(uint8_t* rdram, uint32_t root, double brightness) {
    const int slot = task_slot(root);
    if (slot < 0 || !course_tasks[slot].ready.exchange(false, std::memory_order_acquire)) return false;
    const auto& task = course_tasks[slot];
    for (const auto address : *task.exponents) put_word(rdram, address, scenery_exponent_command(brightness));
    // Only the graphics consumer writes display-list image pointers. Each
    // frame's texels remain immutable while RT64 uploads or reuses them.
    for (const auto& image : *task.images) {
        const float t = image.flags ? task.elapsed : image.times.back() * (task.driving ? 1.f : task.countdown);
        const size_t index = animation_key(image.times, image.flags, t).index;
        for (const auto address : image.commands) put_word(rdram, address, image.frames[index]);
    }
    return true;
}

} // namespace lambo::wdc

extern "C" int lambo_wdc_near_row(uint8_t* rdram) {
    using namespace lambo::wdc;
    if (!imported_geometry(rdram)) return 0;
    const unsigned camera = half(rdram, 0x800bf1cc);
    const unsigned candidate = half(rdram, 0x8009869c);
    if (camera >= track_rows || candidate >= track_rows) return 0;
    const unsigned distance = (candidate + track_rows - camera) % track_rows;
    return distance <= 2 || distance >= track_rows - 2;
}

extern "C" int32_t lambo_wdc_row_residual(uint8_t* rdram, uint32_t segment, unsigned axis) {
    using namespace lambo::wdc;
    const uint32_t offset = segment - baseline[4].address;
    if (offset >= track_rows * 64 || offset % 64 || axis > 1 || !imported_geometry(rdram)) return 0;
    return static_cast<int32_t>(word(rdram, geometry_metadata + 8 + (offset / 64) * 8 + axis * 4));
}

extern "C" uint32_t lambo_wdc_map_percent(uint8_t* rdram) {
    using namespace lambo::wdc;
    return imported_geometry(rdram) ? word(rdram, geometry_metadata + 4) : 100;
}

extern "C" void lambo_wdc_select_course(int course, int mode) {
    using namespace lambo::wdc;
    if (!catalog || course < 0 || course > int(course_count)) return;
    selection = course; // 0 for the stock circuit
    selected_mode = mode;
}

extern "C" void lambo_wdc_scroll(uint8_t* rdram, int step) {
    using namespace lambo::wdc;
    if (!catalog) return;
    update_mode(rdram);
    if (!is_eligible(rdram)) {
        selection = 0;
        return;
    }
    auto& cursor = half(rdram, cursor_address);
    if (cursor != 0) selection = 0;
    const int stock_count = half(rdram, players_address) >= 3 ? 3 : 6;
    const int count = stock_count + course_count;
    const int current = selection ? stock_count - 1 + selection : cursor;
    const int next = (current + step + count) % count;
    selection = next >= stock_count ? next - stock_count + 1 : 0;
    // The caller, guest/circuit_menu.c, takes its usual step next.
    cursor = ((selection ? 0 : next) - step + stock_count) % stock_count;
    LAMBO_LOG_DEBUG("wdc", "circuit arrow %d selected %s\n", step,
        selection ? (*catalog)[selection - 1].title.data() : "stock circuit");
}

extern "C" void lambo_course_step(uint8_t* rdram, recomp_context* ctx) {
    lambo_wdc_scroll(rdram, static_cast<int32_t>(ctx->r4));
}

extern "C" void lambo_wdc_draw_name(uint8_t* rdram, recomp_context* ctx) {
    using namespace lambo::wdc;
    if (!catalog) return;
    const Course* course = selected(rdram);
    if (!course) {
        preview_course(rdram, nullptr);
        return;
    }
    if (ctx->r4 != 0 || !preview_course(rdram, course)) return;
    // Borrow space below the caller's stack. The text call is synchronous,
    // and its own ABI frame grows below the temporary 32-byte string.
    auto args = *ctx;
    args.r29 -= 0x80;
    const uint32_t title = static_cast<uint32_t>(args.r29) + 0x40;
    if (title < 0x80000000 || title > 0x80800000 - course->title.size()) return;
    for (size_t i = 0; i < course->title.size(); ++i) byte(rdram, title + i) = course->title[i];
    args.r4 = static_cast<int32_t>(title);
    args.r5 = 160;
    args.r6 = 200;
    args.r7 = 1;
    func_8004CCB4(rdram, &args);
}

extern "C" void lambo_wdc_on_savestate_loaded(uint8_t* rdram) {
    using namespace lambo::wdc;
    clear_scene_state();
    active_map = nullptr;
    if (!imported_geometry(rdram)) return;

    bool marked = false;
    const Course* course = identify_imported_course(rdram, marked);
    if (!course) {
        retire_scene_lists(rdram);
        LAMBO_LOG_WARN("wdc", "savestate restored an unknown imported course; retired its scene lists\n");
        return;
    }

    SceneLists lists;
    if (!lists.install(rdram, *course)) {
        retire_scene_lists(rdram);
        LAMBO_LOG_WARN("wdc", "could not restore imported course memory; retired its scene lists\n");
        return;
    }
    for (const auto& span : baseline) {
        if (span.kind == 5) replace_road_list(rdram, span, lists.rows[span.row]);
    }
    if (marked && logical_match(rdram, map.address, course->minimap)) {
        for (size_t i = 0; i < stock_map.size(); ++i) stock_map[i] = byte(rdram, stock_map_backup + i);
        active_map = course;
    }
    activate_scene(*course, lists);
    LAMBO_LOG_INFO("wdc", "restored %s after a savestate load\n", course->title.data());
}

extern "C" void lambo_wdc_on_track_loaded(uint8_t* rdram) {
    using namespace lambo::wdc;
    if (!catalog) return;
    preview_course(rdram, nullptr);
    const Course* course = selected(rdram);
    if (!course || half(rdram, current_circuit) != 0) return;
    if (install_course(rdram, *course, selection - 1)) {
        LAMBO_LOG_INFO("wdc", "loaded %s\n", course->title.data());
    } else {
        warn_baseline();
    }
}
