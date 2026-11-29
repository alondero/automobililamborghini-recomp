#include "lambo_wdc.h"
#include "lambo_file.h"

#include "miniz.h"
#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace lambo::wdc {
namespace {

using Bytes = std::span<const uint8_t>;
constexpr uint64_t rom_size = 16 * 1024 * 1024;
// USA .z64, independently identified by SHA-256 in tools/wdc_courses.py.
constexpr XXH128_hash_t usa_rom{0x1bf1e67dcfa21fb8ULL, 0xa0d6ecfc047e9508ULL};
constexpr std::array<char, 8> cache_magic{'L', 'A', 'W', 'D', 'C', 1, 0, 0};
constexpr size_t header_size = cache_magic.size() + 1 + sizeof(XXH128_canonical_t);
static_assert(sizeof(Course) == 32 + (stations + 1) * 32 + waypoint_count * 8 + spawn_count * 28 + map_size);

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

Bytes slice(Bytes data, size_t offset, size_t size) {
    require(offset <= data.size() && size <= data.size() - offset, "The WDC cartridge contains an invalid asset range.");
    return data.subspan(offset, size);
}

uint32_t integer(Bytes data, size_t offset, size_t width = 4) {
    uint32_t result = 0;
    for (uint8_t byte : slice(data, offset, width)) result = (result << 8) | byte;
    return result;
}

void put(std::span<uint8_t> data, size_t offset, uint32_t value, unsigned width) {
    for (unsigned byte = 0; byte < width; ++byte)
        data[offset + width - 1 - byte] = static_cast<uint8_t>(value >> (8 * byte));
}

// A city archive contains multiple independently compressed, even-aligned
// zlib blocks. Decode only the header and course sections we consume.
std::vector<uint8_t> unpack(Bytes packed) {
    const size_t end = integer(packed, 0);
    const size_t size = integer(packed, 4);
    require(end >= 8 && end <= packed.size() && size && size <= rom_size, "Invalid WDC compressed asset.");
    std::vector<uint8_t> result(size);
    size_t written = 0;
    for (size_t pos = 8; pos < end;) {
        const auto length = integer(packed.first(end), pos);
        const auto block = slice(packed.first(end), pos + 4, length);
        mz_ulong decoded = static_cast<mz_ulong>(size - written);
        auto consumed = static_cast<mz_ulong>(length);
        require(mz_uncompress2(result.data() + written, &decoded, block.data(), &consumed) == MZ_OK && consumed == length,
                "Could not decompress a WDC course asset.");
        written += decoded;
        pos = (pos + 4 + length + 1) & ~size_t{1};
        require(pos <= end + 1, "Invalid WDC asset padding.");
    }
    require(written == size, "Incorrect WDC asset length.");
    return result;
}

struct Point { double x, y, z; };
double distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

Point read_point(Bytes data, size_t offset) {
    // WDC stores the planar pair first, followed by elevation.
    const Point p{std::bit_cast<float>(integer(data, offset)),
                  std::bit_cast<float>(integer(data, offset + 8)),
                  std::bit_cast<float>(integer(data, offset + 4))};
    require(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z), "A WDC path contains an invalid coordinate.");
    return p;
}

std::vector<Point> read_path(Bytes rom, unsigned index, Course& course) {
    const size_t record = 0x97134 + 80 * index;
    const size_t city = 0x91550 + uint64_t{68} * integer(rom, record);
    const uint32_t layout = integer(rom, record + 16);
    const bool reverse = rom[record + 12] != 0;
    require(layout < 3, "Unknown WDC layout.");
    const auto name = slice(rom, integer(rom, city) - 0x80000000u + 0xc00u, course.title.size() - 3);
    const auto name_end = std::find(name.begin(), name.end(), 0);
    require(name_end != name.end() && name_end != name.begin(), "Invalid WDC course name.");
    auto next = std::transform(name.begin(), name_end, course.title.begin(), [](uint8_t c) {
        return static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    });
    *next++ = ' ';
    *next++ = static_cast<char>('A' + layout);
    if (reverse) *next = 'R';

    const size_t start = integer(rom, city + 20);
    const auto archive = slice(rom, start, integer(rom, city + 24) - start);
    const auto header = unpack(archive);
    const size_t base = integer(archive, 0);
    const size_t directory = integer(header, 0x64);
    const size_t group = integer(header, integer(header, 0x54) + 4 * layout);
    const auto count = integer(header, group);
    const size_t indices = integer(header, group + 4);
    require(count && count <= 512, "Invalid WDC course section count.");
    std::vector<std::vector<Point>> sections;
    for (size_t i = 0; i < count; ++i) {
        const size_t entry = directory + 12 * integer(header, indices + 2 * i, 2);
        const size_t first = integer(header, entry), last = integer(header, entry + 4);
        const auto section = unpack(slice(archive, base + first, last - first));
        const size_t offset = integer(header, entry + 8);
        const size_t samples = size_t{integer(section, offset + 8)} + 1;
        slice(section, offset + 40, samples * 24);
        auto& points = sections.emplace_back();
        for (size_t j = 0; j < samples; ++j) points.push_back(read_point(section, offset + 40 + 24 * j));
    }
    auto nearest = [&sections](Point point) {
        return std::min_element(sections.begin(), sections.end(), [point](const auto& a, const auto& b) {
            return distance(a.front(), point) < distance(b.front(), point);
        });
    };
    auto first = nearest(read_point(header, 0x174));
    auto path = std::move(*first);
    sections.erase(first);
    while (!sections.empty()) {
        auto following = nearest(path.back());
        require(distance(path.back(), following->front()) <= 1, "A WDC course has a disconnected route.");
        path.insert(path.end(), following->begin() + 1, following->end());
        sections.erase(following);
    }
    require(path.size() > 3 && distance(path.front(), path.back()) <= 1, "A WDC route does not close.");
    path.pop_back();
    if (reverse) std::reverse(path.begin() + 1, path.end());
    return path;
}

double wrap(double value) { return value - std::floor(value); }
int round_even(double value) {
    const double lower = std::floor(value);
    const int lower_int = static_cast<int>(lower);
    return lower_int + (value - lower > 0.5 || (value - lower == 0.5 && lower_int % 2 != 0));
}

class Route {
    std::vector<Point> points;
    std::vector<double> distances{0};

public:
    explicit Route(std::vector<Point> path) : points(std::move(path)) {
        const auto [minx, maxx] = std::minmax_element(points.begin(), points.end(), [](Point a, Point b) { return a.x < b.x; });
        const auto [minz, maxz] = std::minmax_element(points.begin(), points.end(), [](Point a, Point b) { return a.z < b.z; });
        const double width = std::max(maxx->x - minx->x, maxz->z - minz->z);
        require(width > 0, "A WDC course has no horizontal extent.");
        const double cx = (minx->x + maxx->x) / 2, cz = (minz->z + maxz->z) / 2;
        const double bottom = std::min_element(points.begin(), points.end(), [](Point a, Point b) { return a.y < b.y; })->y;
        const double scale = 54000 / width;
        for (auto& p : points) {
            p = {(p.x - cx) * scale, (p.y - bottom) * scale, (p.z - cz) * scale};
            require(p.y <= std::numeric_limits<int16_t>::max(), "A WDC course exceeds the game's height range.");
        }
        points.push_back(points.front());
        for (size_t i = 1; i < points.size(); ++i)
            distances.push_back(distances.back() + std::hypot(points[i].x - points[i - 1].x, points[i].z - points[i - 1].z));
    }

    double length() const { return distances.back(); }

    Point sample(double fraction, double offset = 0) const {
        const double d = wrap(fraction) * length();
        const auto upper = std::upper_bound(distances.begin(), distances.end(), d);
        const size_t i = static_cast<size_t>(upper - distances.begin() - 1);
        const Point a = points[i], b = points[i + 1];
        const double t = (d - distances[i]) / (distances[i + 1] - distances[i]);
        Point p{a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)};
        if (offset != 0) {
            const Point prev = sample(fraction - 1.0 / stations), next = sample(fraction + 1.0 / stations);
            const double dx = next.x - prev.x, dz = next.z - prev.z;
            const double chord = std::hypot(dx, dz);
            require(chord > 0, "A WDC road has a degenerate bend.");
            const double cross = std::abs((p.x - prev.x) * (next.z - p.z) - (p.z - prev.z) * (next.x - p.x));
            if (cross != 0) {
                const double radius = std::hypot(p.x - prev.x, p.z - prev.z) *
                                      std::hypot(next.x - p.x, next.z - p.z) * chord / (2 * cross);
                offset = std::copysign(std::min(std::abs(offset), 0.4 * radius), offset);
            }
            p.x -= offset * dz / chord;
            p.z += offset * dx / chord;
        }
        return p;
    }
};

struct Vertex { int x, y, z; };
int64_t cross(Vertex a, Vertex b, Vertex p) {
    return int64_t{b.x - a.x} * (p.z - a.z) - int64_t{b.z - a.z} * (p.x - a.x);
}

void build_course(const Route& route, Course& course) {
    constexpr double half_width = 600;
    std::array<Vertex, (stations + 1) * 2> vertices;
    for (unsigned i = 0; i <= stations; ++i) {
        const double fraction = double(i % stations) / stations;
        for (unsigned side = 0; side < 2; ++side) {
            const auto p = route.sample(fraction, side == 0 ? -half_width : half_width);
            const unsigned id = 2 * i + side;
            const Vertex v{round_even(p.x), round_even(p.y), round_even(p.z)};
            require(std::abs(v.x) <= 32767 && std::abs(v.z) <= 32767, "A WDC course exceeds the game's coordinate range.");
            vertices[id] = v;
            put(course.vertices, id * 16, v.x, 2);
            put(course.vertices, id * 16 + 2, v.y, 2);
            put(course.vertices, id * 16 + 4, v.z, 2);
            put(course.vertices, id * 16 + 12, i % 2 ? 0x555a62ff : 0x6e737bff, 4);
        }
    }
    auto face = [&](unsigned ordinal) -> std::array<Vertex, 3> {
        const unsigned a = ordinal & ~1u, b = a + 1, c = (a + 2) % (2 * stations), d = c + 1;
        if (ordinal % 2 == 0) return {vertices[a], vertices[b], vertices[c]};
        return {vertices[b], vertices[d], vertices[c]};
    };
    for (unsigned i = 0; i < 2 * stations; ++i) {
        const auto [a, b, c] = face(i);
        require(cross(a, b, c) < 0, "A WDC course has a folded road triangle.");
    }

    for (unsigned i = 0; i < waypoint_count; ++i) {
        const double position = i < 250 ? i : i <= 283 ? 216 + (i - 250) * 34.0 / 33 : 250 + (i - 283) * 18.0 / 22;
        const double pit_offset = i < 250 ? 0 : 400 * std::sin(std::numbers::pi * (i - 250) / 55);
        const auto p = route.sample(position / 250, -pit_offset);
        put(course.waypoints, i * 8, std::bit_cast<uint32_t>(static_cast<float>(round_even(p.x) / 100.0)), 4);
        put(course.waypoints, i * 8 + 4, std::bit_cast<uint32_t>(static_cast<float>(round_even(p.z) / 100.0)), 4);
    }

    for (unsigned i = 0; i < spawn_count; ++i) {
        const bool reverse = i >= 8;
        const unsigned slot = i % 8;
        const double stagger = (slot / 2) * 900.0 / route.length();
        const double fraction = reverse ? 1.0 / 250 + stagger : 248.0 / 250 - stagger;
        const auto a = route.sample(fraction - 0.0001), b = route.sample(fraction + 0.0001);
        int heading = round_even(std::atan2(b.x - a.x, b.z - a.z) * (180 / std::numbers::pi) + 180 * reverse);
        heading = (heading + 360) % 360;
        const double progress = wrap(fraction) * stations;
        const unsigned station = static_cast<unsigned>(progress);
        const double along = progress - station;
        const double across = 0.5 + (slot % 2 ? -350.0 : 350.0) / (2 * half_width);
        const bool second = along + across > 1;
        const auto [p, q, r] = face(2 * station + second);
        const double u = second ? 1 - along : 1 - across - along;
        const double v = second ? across + along - 1 : across;
        const double w = second ? 1 - across : along;
        const Vertex spawn{round_even(u * p.x + v * q.x + w * r.x),
                           round_even(u * p.y + v * q.y + w * r.y),
                           round_even(u * p.z + v * q.z + w * r.z)};
        unsigned seed = 2 * station;
        const auto [first, middle, last] = face(seed);
        if (cross(first, middle, spawn) > 0 || cross(middle, last, spawn) > 0 || cross(last, first, spawn) > 0) ++seed;
        const auto [s, t, e] = face(seed);
        require(cross(s, t, spawn) <= 0 && cross(t, e, spawn) <= 0 && cross(e, s, spawn) <= 0,
                "A WDC starting grid falls outside the road.");
        const int waypoint = round_even(wrap(fraction) * 250) % 250;
        const std::array<int, 7> values{spawn.x, spawn.y, spawn.z, heading, static_cast<int>(seed),
                                       waypoint <= 17 ? 36 : waypoint <= 215 ? 37 : 38, waypoint};
        for (unsigned field = 0; field < values.size(); ++field) put(course.grid, i * 28 + field * 4, values[field], 4);
    }

    std::array<double, 80 * 80> distances;
    distances.fill(2);
    constexpr double scale = 0.061 * 78 / 8000;
    for (unsigned i = 0; i < stations; ++i) {
        const auto p = route.sample(double(i) / stations);
        const double u = 39 + p.x * scale, v = 39 - p.z * scale;
        for (int y = std::max(0, static_cast<int>(std::ceil(v - 1.5))); y < 80 && y <= v + 1.5; ++y)
            for (int x = std::max(0, static_cast<int>(std::ceil(u - 1.5))); x < 80 && x <= u + 1.5; ++x)
                distances[y * 80 + x] = std::min(distances[y * 80 + x], std::hypot(x - u, y - v));
    }
    for (size_t i = 0; i < distances.size(); ++i) {
        const double coverage = std::clamp(1.5 - distances[i], 0.0, 1.0);
        if (coverage > 0) course.minimap[i / 2] |= (2 * round_even(7 * coverage) + 1) << (i % 2 == 0 ? 4 : 0);
    }
}

XXH128_hash_t checksum(const Catalog& catalog, bool enabled) {
    return XXH3_128bits_withSeed(&catalog, sizeof(catalog), enabled);
}

std::filesystem::path cache_directory(const std::filesystem::path& profile) {
    return profile / "mod_config" / "wdc";
}

std::string publish(const std::filesystem::path& directory, const Catalog& catalog, bool enabled) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec) return "Could not create the course cache folder.";
    // A private directory gives simultaneous game instances separate
    // staging files. Only the final atomic move changes the active profile.
    std::random_device random;
    const auto staging = directory / ("wdc-setup-" + std::to_string(random()) + "-" + std::to_string(random()));
    if (!fs::create_directory(staging, ec)) return "Could not create a temporary course cache.";
    const auto source = staging / cache_filename;
    std::ofstream out(source, std::ios::binary);
    XXH128_canonical_t hash;
    XXH128_canonicalFromHash(&hash, checksum(catalog, enabled));
    out.write(cache_magic.data(), cache_magic.size());
    out.put(enabled ? 1 : 0);
    out.write(reinterpret_cast<const char*>(&hash), sizeof(hash));
    out.write(reinterpret_cast<const char*>(&catalog), sizeof(catalog));
    out.close();
    std::string error;
    const bool saved = out && file::atomic_replace(source, directory / cache_filename, error);
    fs::remove(source, ec);
    fs::remove(staging, ec);
    return saved ? std::string{} : "Could not save courses in the game profile. Check that the folder is writable.";
}

bool valid(const Course& course) {
    const auto end = std::find(course.title.begin(), course.title.end(), '\0');
    if (end == course.title.begin() || end == course.title.end() ||
        !std::all_of(course.title.begin(), end, [](char c) { return c == ' ' || (c >= 'A' && c <= 'Z'); })) return false;
    for (unsigned i = 0; i < spawn_count; ++i) {
        const size_t at = i * 28;
        for (size_t coordinate = 0; coordinate < 12; coordinate += 4)
            if (std::abs(int64_t{static_cast<int32_t>(integer(course.grid, at + coordinate))}) > 32767) return false;
        const uint32_t region = integer(course.grid, at + 20);
        if (integer(course.grid, at + 12) >= 360 || integer(course.grid, at + 16) >= 2 * stations ||
            region < 36 || region > 38 || integer(course.grid, at + 24) >= 250) return false;
    }
    for (size_t i = 0; i < course.waypoints.size(); i += 4)
        if (!(std::abs(std::bit_cast<float>(integer(course.waypoints, i))) <= 327.67f)) return false;
    return true;
}

} // namespace

std::string prepare(const std::filesystem::path& profile, const std::filesystem::path& path, const Progress& progress) {
    try {
        if (progress && !progress(0)) return "Course preparation cancelled.";
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        require(bool(input), "Could not open the selected World Driver Championship ROM.");
        require(input.tellg() == static_cast<std::streamoff>(rom_size), "Choose the North American World Driver Championship ROM in .z64 format.");
        std::vector<uint8_t> rom(rom_size);
        input.seekg(0);
        require(bool(input.read(reinterpret_cast<char*>(rom.data()), rom.size())), "Could not read the complete World Driver Championship ROM.");
        require(XXH128_isEqual(XXH3_128bits(rom.data(), rom.size()), usa_rom),
                "Choose an unmodified North American World Driver Championship ROM in big-endian .z64 format.");
        auto catalog = std::make_unique<Catalog>();
        for (unsigned i = 0; i < catalog->size(); ++i) {
            auto& course = (*catalog)[i];
            build_course(Route(read_path(rom, i, course)), course);
            require(valid(course), "A converted course exceeds the game's supported limits.");
            if (progress && !progress(i + 1)) return "Course preparation cancelled.";
        }
        return publish(cache_directory(profile), *catalog, true);
    } catch (const std::exception& error) {
        return error.what();
    }
}

namespace {

Profile read_cache(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) && !ec) return {};
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in || in.tellg() != static_cast<std::streamoff>(header_size + sizeof(Catalog))) return {State::Invalid, {}};
    in.seekg(0);
    auto magic = cache_magic;
    in.read(magic.data(), magic.size());
    const int enabled = in.get();
    XXH128_canonical_t hash;
    in.read(reinterpret_cast<char*>(&hash), sizeof(hash));
    auto catalog = std::make_unique<Catalog>();
    if (magic != cache_magic || (enabled != 0 && enabled != 1) ||
        !in.read(reinterpret_cast<char*>(catalog.get()), sizeof(Catalog)) ||
        !XXH128_isEqual(XXH128_hashFromCanonical(&hash), checksum(*catalog, enabled != 0)) ||
        !std::all_of(catalog->begin(), catalog->end(), valid)) return {State::Invalid, {}};
    return {enabled ? State::Enabled : State::Disabled, std::move(catalog)};
}

} // namespace

Profile read_profile(const std::filesystem::path& profile) {
    namespace fs = std::filesystem;
    const auto directory = cache_directory(profile);
    const auto current_path = directory / cache_filename;
    auto current = read_cache(current_path);
    if (current.state != State::Missing) return current;

    const auto legacy_path = profile / cache_filename;
    auto legacy = read_cache(legacy_path);
    if (legacy.catalog) {
        std::error_code ec;
        fs::create_directories(directory, ec);
        // Publish the validated file atomically without replacing another
        // instance's selection. Keep reading the legacy cache if linking fails.
        if (!ec) fs::create_hard_link(legacy_path, current_path, ec);
        if (!ec) {
            fs::remove(legacy_path, ec);
            return legacy;
        }
    }
    current = read_cache(current_path);
    if (current.state != State::Missing) return current;
    return legacy;
}

std::string set_enabled(const std::filesystem::path& profile, bool enabled) {
    try {
        const auto current = read_profile(profile);
        if (!current.catalog) return "Import the USA World Driver Championship ROM to prepare the courses.";
        return publish(cache_directory(profile), *current.catalog, enabled);
    } catch (const std::exception& error) {
        return error.what();
    }
}

} // namespace lambo::wdc
