#include "lambo_wdc.h"
#include "lambo_file.h"

#include "miniz.h"
#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <numbers>
#include <map>
#include <optional>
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
constexpr std::array<char, 8> cache_magic{'L', 'A', 'W', 'D', 'C', 6, 0, 0};
constexpr size_t header_size = cache_magic.size() + 1 + sizeof(XXH128_canonical_t);
static_assert(sizeof(CourseGeometry) == 32 + (stations + track_rows) * 32 + track_rows * 12 + waypoint_count * 8 + spawn_count * 28 + map_size + 1);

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

std::vector<Point> read_path(Bytes rom, unsigned index, Course& course, Bytes archive, Bytes header) {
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
    Point origin{};
    bool local_coordinates;
    unsigned map_percent;

public:
    explicit Route(std::vector<Point> path) : points(std::move(path)) {
        const auto [minx, maxx] =
            std::minmax_element(points.begin(), points.end(), [](Point a, Point b) { return a.x < b.x; });
        const auto [minz, maxz] =
            std::minmax_element(points.begin(), points.end(), [](Point a, Point b) { return a.z < b.z; });
        origin = {(minx->x + maxx->x) / 2,
                  std::min_element(points.begin(), points.end(), [](Point a, Point b) { return a.y < b.y; })->y,
                  (minz->z + maxz->z) / 2};
        const double span = std::max(maxx->x - minx->x, maxz->z - minz->z);
        require(span > 0, "Empty WDC course extent.");
        local_coordinates = span + 32 > 635;
        map_percent = std::min(100u, static_cast<unsigned>(std::floor(124000 / span)));
        for (auto& p : points) {
            p = transform(p);
            require(p.y <= std::numeric_limits<int16_t>::max(), "A WDC course exceeds the game's height range.");
        }
        points.push_back(points.front());
        for (size_t i = 1; i < points.size(); ++i)
            distances.push_back(distances.back() +
                                std::hypot(points[i].x - points[i - 1].x, points[i].z - points[i - 1].z));
    }

    // read_point exchanges WDC's planar Y and elevation Z. Reflect X
    // as well to preserve handedness, including lettering and turn direction.
    Point rotate(Point p) const { return {-p.x, p.y, p.z}; }
    Point unrotate(Point p) const { return rotate(p); }
    Point transform(Point p) const { return {(origin.x - p.x) * 100, (p.y - origin.y) * 100, (p.z - origin.z) * 100}; }
    Point source(Point p) const { return {origin.x - p.x / 100, origin.y + p.y / 100, origin.z + p.z / 100}; }
    Point row_origin(unsigned row) const {
        if (!local_coordinates)
            return {};
        const Point p = sample((row + 0.5) / track_rows);
        return {double(round_even(p.x)), 0, double(round_even(p.z))};
    }
    unsigned minimap_percent() const { return map_percent; }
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
                const double radius = std::hypot(p.x - prev.x, p.z - prev.z) * std::hypot(next.x - p.x, next.z - p.z) *
                                      chord / (2 * cross);
                offset = std::copysign(std::min(std::abs(offset), 0.4 * radius), offset);
            }
            p.x -= offset * dz / chord;
            p.z += offset * dx / chord;
        }
        return p;
    }
};

int16_t signed_half(Bytes bytes, size_t pos) {
    return std::bit_cast<int16_t>(static_cast<uint16_t>(integer(bytes, pos, 2)));
}

Point fixed_origin(Bytes section, size_t pos) {
    auto coord = [&](unsigned offset) { return std::bit_cast<int32_t>(integer(section, pos + offset)) / 65536.0; };
    return {coord(0), coord(8), coord(4)};
}

// Animated material slots in the city header are DMA destinations. Their
// initial contents can be entirely white. Use authored frames from the
// archive, including the green race-light palette after the countdown.
void initialize_material_frames(Bytes archive, std::vector<uint8_t>& header) {
    const size_t base = integer(archive, 0), records = integer(header, 0x16c);
    for (size_t i = 0; i < integer(header, 0x170); ++i) {
        const size_t anim = records + i * 48;
        const size_t frames = integer(header, anim);
        require(frames > 0, "Empty WDC texture animation.");
        const size_t frame = integer(header, anim + 16) == 0 ? frames - 1 : 0;
        for (unsigned kind = 0; kind < 2; ++kind) {
            const size_t offsets = integer(header, anim + 40 + kind * 4);
            if (!offsets) continue;
            const size_t bytes = integer(header, anim + 24 + kind * 4);
            const size_t dest = integer(header, anim + 32 + kind * 4);
            const auto source = slice(archive, base + integer(header, offsets + 4 * frame), bytes);
            slice(header, dest, bytes);
            std::copy(source.begin(), source.end(), header.begin() + dest);
        }
    }
}

MaterialFrames material_frames(Bytes archive, Bytes header, size_t image, size_t length, unsigned kind) {
    const size_t base = integer(archive, 0), records = integer(header, 0x16c);
    for (size_t i = 0; i < integer(header, 0x170); ++i) {
        const size_t anim = records + i * 48;
        const size_t offsets = integer(header, anim + 40 + 4 * kind);
        const size_t dest = integer(header, anim + 32 + 4 * kind);
        const size_t size = integer(header, anim + 24 + 4 * kind);
        if (!offsets || image < dest || image - dest + length > size) continue;
        MaterialFrames result;
        result.flags = integer(header, anim + 16);
        const size_t count = integer(header, anim), times = integer(header, anim + 20);
        require(count && count <= 256, "Invalid WDC animation length.");
        for (size_t frame = 0; frame < count; ++frame) {
            result.times.push_back(std::bit_cast<float>(integer(header, times + frame * 4)));
            auto data = slice(archive, base + integer(header, offsets + frame * 4) + image - dest, length);
            result.pixels.insert(result.pixels.end(), data.begin(), data.end());
        }
        return result;
    }
    return {};
}

SceneTexture read_material(Bytes archive, Bytes header, unsigned material, bool sky) {
    SceneTexture texture;
    // The sky packet sets its own combiner before drawing the 0x11c
    // material bank (WDC 0x800256C0). Its tint comes from the city header.
    // During a settled race, the sky's primitive alpha is 255.
    if (sky) {
        texture.combine_w0 = 0xfc157e2a;
        texture.combine_w1 = 0x33fdfcfe;
        texture.primitive = integer(header, 0x378) | 255u;
    }
    const unsigned material_bank = sky ? 0x11c : 0xf4;
    // The city has parallel per-material lists for RDP state, image DMA and
    // palette DMA. Only copy texture data and tile-zero addressing parameters.
    for (unsigned table : {material_bank, material_bank + 4, material_bank + 8}) {
        size_t pc = integer(header, integer(header, table) + material * 4);
        uint32_t image = 0;
        for (;;) {
            const uint32_t a = integer(header, pc), b = integer(header, pc + 4);
            pc += 8;
            if (a >> 24 == 0xdf) break;
            switch (a >> 24) {
            case 0xfc:
                texture.combine_w0 = a;
                texture.combine_w1 = b;
                break;
            case 0xfa:
                texture.primitive = b;
                break;
            case 0xfb:
                texture.environment = b;
                break;
            case 0xfd:
                require(a == 0xfd100000, "Unexpected WDC texture transfer format.");
                image = b;
                break;
            case 0xf3: {
                texture.load_block = b;
                const auto pixels = slice(header, image, 2 * (1 + ((b >> 12) & 0xfff)));
                texture.texels.assign(pixels.begin(), pixels.end());
                texture.texel_frames = material_frames(archive, header, image, pixels.size(), 0);
                break;
            }
            case 0xf0: {
                texture.load_tlut = b;
                const auto colors = slice(header, image, 2 * (1 + ((b >> 14) & 0x3ff)));
                texture.palette.assign(colors.begin(), colors.end());
                texture.palette_frames = material_frames(archive, header, image, colors.size(), 1);
                break;
            }
            case 0xf5:
                if (!(b >> 24)) { texture.tile_w0 = a; texture.tile_w1 = b; }
                break;
            case 0xf2:
                if (!(b >> 24)) { texture.size_w0 = a; texture.size_w1 = b; }
                break;
            }
        }
    }
    require(!texture.texels.empty() && texture.tile_w0 && texture.size_w0, "Incomplete WDC material.");
    return texture;
}

Scene build_scene(Bytes archive, Bytes header, unsigned layout, const Route& route) {
    const size_t group = integer(header, integer(header, 0x3c) + 4 * layout);
    const size_t directory = integer(header, 0x44);
    const auto count = integer(header, group), list = integer(header, group + 4);
    const size_t base = integer(archive, 0);
    Scene scene;
    std::vector<uint16_t> world_materials(integer(header, 0xf0), untextured);
    std::vector<uint16_t> sky_materials(integer(header, 0x128), untextured);
    std::array<Point, stations> anchors;
    for (unsigned i = 0; i < stations; ++i) anchors[i] = route.sample(double(i) / stations);
    auto nearest_row = [&](Point center) {
        size_t station = 0;
        double best = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < anchors.size(); ++i) {
            const auto p = anchors[i];
            const double dx = p.x-center.x, dy = p.y-center.y, dz = p.z-center.z;
            const double squared = dx*dx + dy*dy + dz*dz;
            if (squared < best) { best = squared; station = i; }
        }
        return static_cast<uint8_t>(((2 * station + 1) * track_rows - 1) / (2 * stations));
    };

    auto mesh = [&](Bytes section, size_t descriptor, Point center, bool billboard, bool sky,
                    std::span<const uint16_t> joints = {}) {
        auto& materials = sky ? sky_materials : world_materials;
        const auto target = route.transform(center);
        const auto instance_row = billboard ? nearest_row(target) : sky_row;
        uint16_t instance = 0;
        if (billboard) {
            require(scene.billboard_pivots.size() < 4096, "Invalid WDC billboard count.");
            const Point origin = route.row_origin(instance_row);
            scene.billboard_pivots.push_back({round_even(target.x-origin.x), round_even(target.y), round_even(target.z-origin.z)});
            instance = static_cast<uint16_t>(scene.billboard_pivots.size());
        }
        const size_t xyz = integer(section, descriptor), polys = integer(section, descriptor + 8);
        const auto num = integer(section, descriptor + 12);
        const size_t uvs = integer(section, descriptor + 16), colors = integer(section, descriptor + 24);
        for (unsigned j = 0; j < num; ++j) {
            const size_t poly = polys + 32 * j;
            if (integer(section, poly + 2, 2) & (sky ? 0x100 : rejected_faces(layout))) continue;
            const auto material = integer(section, poly + 4, 1);
            require(material < materials.size(), "Invalid WDC material index.");
            if (materials[material] == untextured) {
                materials[material] = static_cast<uint16_t>(scene.textures.size());
                scene.textures.push_back(read_material(archive, header, material, sky));
            }
            const int sides = signed_half(section, poly + 14) < 0 ? 3 : 4;
            std::array<SceneVertex, 4> vertices;
            Point centroid{};
            for (int k = 0; k < sides; ++k) {
                const size_t index = integer(section, poly + 8 + k * 2, 2);
                if (!joints.empty()) {
                    require(index < joints.size() && joints[index] && (k == 0 || instance == joints[index]),
                            "Invalid WDC scenery joint.");
                    instance = joints[index];
                }
                const size_t v = xyz + 6 * index;
                const size_t uv = uvs + 4 * integer(section, poly + 16 + k * 2, 2);
                const size_t color = colors + 4 * integer(section, poly + 24 + k * 2, 2);
                slice(section, color, 4);
                const double dx = signed_half(section, v) / 32., dz = signed_half(section, v + 2) / 32.;
                const double dy = signed_half(section, v + 4) / 32.;
                const Point p = !joints.empty() ? Point{dx * 32, dz * 32, dy * 32} :
                    sky ? route.rotate({dx * 32, dy * 32, dz * 32}) :
                    billboard ? route.rotate({dx * 100, dy * 100, dz * 100}) :
                    route.transform({center.x + dx, center.y + dy, center.z + dz});
                centroid.x += p.x / sides; centroid.y += p.y / sides; centroid.z += p.z / sides;
                vertices[k] = {round_even(p.x), round_even(p.y), round_even(p.z),
                               signed_half(section, uv), signed_half(section, uv + 2),
                               section[color], section[color + 1], section[color + 2], section[color + 3]};
            }
            const auto row = !joints.empty() ? actors_row : (sky || billboard) ? instance_row : nearest_row(centroid);
            if (row < sky_row && !billboard) {
                const Point origin = route.row_origin(row);
                for (int k = 0; k < sides; ++k) {
                    vertices[k].x -= round_even(origin.x);
                    vertices[k].z -= round_even(origin.z);
                }
            }
            for (int k = 2; k < sides; ++k)
                scene.triangles.push_back({materials[material], row, {vertices[0], vertices[k - 1], vertices[k]}, instance});
        }
    };
    // The city panorama is a mesh centered on the camera. Retain its original
    // shell radius and convert only the up axis for the sky pass.
    mesh(header, integer(header, 0xc), {}, false, true);
    for (unsigned i = 0; i < count; ++i) {
        const size_t entry = directory + 12 * integer(header, list + i * 2, 2);
        const size_t first = integer(header, entry), last = integer(header, entry + 4);
        const auto section = unpack(slice(archive, base + first, last - first));
        const size_t node = integer(header, entry + 8);
        // Byte 0x1e counts additional fixed detail-model headers; word 0x18
        // is the first one's section offset. They use the same 16-byte layout
        // as the embedded model header at node+8 and are not billboard instances.
        const unsigned additional = integer(section, node + 0x1e, 1);
        const size_t next = integer(section, node + 0x18);
        for (unsigned model = 0; model <= additional; ++model) {
            const size_t info = model ? next + (model - 1) * 0x10 : node + 8;
            mesh(section, integer(section, info), fixed_origin(section, info + 4), false, false);
        }
    }
    // The WDC race submits a second set of animated city objects (0x80010CF0).
    // Their polygon/UV/color layout and near materials match the world mesh,
    // while vertex ranges follow the rigid joint hierarchy at 0x80022660.
    const auto origin = route.transform({});
    scene.actor_origin = {float(origin.x), float(origin.y), float(origin.z)};
    const auto actors = integer(header, 0x2fc);
    auto pose_at = [&](size_t address) {
        ActorPose pose;
        for (size_t k = 0; k < pose.size(); ++k)
            pose[k] = std::bit_cast<float>(integer(header, address + k * 4));
        return pose;
    };
    for (unsigned i = 0; i < integer(header, 0x300); ++i) {
        const size_t actor = actors + 40 * i;
        const auto descriptor = integer(header, actor);
        std::vector<uint16_t> vertices(integer(header, descriptor + 4));
        std::map<uint32_t, size_t> joint_at;
        auto joint = [&](auto&& self, uint32_t node, int parent) -> void {
            const size_t index = scene.actor_joints.size();
            require(index < 256 && joint_at.emplace(node, index).second, "Invalid WDC scenery skeleton.");
            scene.actor_joints.push_back({parent, pose_at(node)});
            const size_t groups = integer(header, node + 48);
            for (unsigned j = 0; j < integer(header, node + 52); ++j) {
                const size_t group = groups + j * 8;
                const size_t first = integer(header, group, 2), length = integer(header, group + 2, 2);
                require(first + length <= vertices.size() && integer(header, group + 4) == 0x3f800000,
                        "Invalid WDC scenery vertex group.");
                std::fill_n(vertices.begin() + first, length, static_cast<uint16_t>(index + 1));
            }
            const size_t children = integer(header, node + 40);
            for (unsigned j = 0; j < integer(header, node + 44); ++j)
                self(self, integer(header, children + j * 4), static_cast<int>(index));
        };
        joint(joint, integer(header, actor + 16), -1);
        const size_t animations = integer(header, actor + 20);
        for (unsigned j = 0; j < integer(header, actor + 24); ++j) {
            const size_t record = animations + 32 * j;
            const auto index = joint_at.find(integer(header, record + 24));
            require(index != joint_at.end(), "Invalid WDC scenery animation target.");
            auto& track = scene.actor_joints[index->second];
            track.flags = integer(header, record + 16);
            const size_t times = integer(header, record + 20), keys = integer(header, record + 28);
            for (unsigned k = 0; k < integer(header, record); ++k) {
                track.times.push_back(std::bit_cast<float>(integer(header, times + 4 * k)));
                track.keys.push_back(pose_at(keys + 40 * k));
            }
        }
        mesh(header, descriptor, {}, false, false, vertices);
    }
    require(!scene.triangles.empty(), "The WDC layout has no scenery.");
    return scene;
}

struct Vertex { int x, y, z; };
int64_t cross(Vertex a, Vertex b, Vertex p) {
    return int64_t{b.x - a.x} * (p.z - a.z) - int64_t{b.z - a.z} * (p.x - a.x);
}

using CrossSection = std::array<Point, 2>;

class RoadMesh {
    using Triangle = std::array<Point, 3>;
    std::vector<Triangle> triangles;
    std::map<std::pair<int, int>, std::vector<size_t>> cells;
    static int cell(double x) { return static_cast<int>(std::floor(x / 32)); }

  public:
    RoadMesh(Bytes archive, Bytes header, unsigned layout) {
        const size_t base = integer(archive, 0), directory = integer(header, 0x30);
        const size_t layout_table = integer(header, 0x28);
        require(layout < integer(header, 0x2c), "Invalid WDC collision layout.");
        const size_t group = integer(header, layout_table + 4 * layout);
        const size_t section_count = integer(header, group), list = integer(header, group + 4);
        for (size_t i = 0; i < section_count; ++i) {
            const size_t index = integer(header, list + i * 2, 2);
            require(index < integer(header, 0x24), "Invalid WDC collision section index.");
            const size_t entry = directory + index * 12;
            const size_t first = integer(header, entry), last = integer(header, entry + 4);
            const auto block = unpack(slice(archive, base + first, last - first));
            const size_t desc = integer(header, entry + 8);
            const size_t faces = integer(block, desc), count = integer(block, desc + 4);
            const size_t vertices = integer(block, desc + 8), size = integer(block, desc + 12);
            slice(block, faces, count * 10);
            slice(block, vertices, size * 20);
            for (size_t j = 0; j < count; ++j) {
                Triangle tri;
                for (unsigned k = 0; k < 3; ++k) {
                    const size_t index = integer(block, faces + j * 10 + k * 2, 2);
                    require(index < size, "Invalid WDC collision triangle.");
                    tri[k] = read_point(block, vertices + index * 20);
                }
                const auto [a, b, c] = tri;
                for (int x = cell(std::min({a.x, b.x, c.x})) - 1; x <= cell(std::max({a.x, b.x, c.x})) + 1; ++x)
                    for (int z = cell(std::min({a.z, b.z, c.z})) - 1; z <= cell(std::max({a.z, b.z, c.z})) + 1; ++z)
                        cells[{x, z}].push_back(triangles.size());
                triangles.push_back(tri);
            }
        }
    }

    std::optional<CrossSection> section(Point point, double dx, double dz) const {
        using Hit = std::pair<double, double>; // lateral displacement, elevation
        using Interval = std::array<Hit, 2>;
        std::vector<Interval> spans;
        std::optional<Interval> best;
        double best_error = std::numeric_limits<double>::infinity();
        const auto candidates = cells.find({cell(point.x), cell(point.z)});
        if (candidates == cells.end())
            return {};
        for (size_t id : candidates->second) {
            Triangle local;
            for (unsigned i = 0; i < 3; ++i) {
                const auto p = triangles[id][i];
                const double x = p.x - point.x, z = p.z - point.z;
                local[i] = {x * dx + z * dz, p.y, z * dx - x * dz};
            }
            Interval hits;
            unsigned n = 0;
            for (unsigned i = 0; i < 3; ++i) {
                const auto a = local[i], b = local[(i + 1) % 3];
                if ((a.x <= 0) == (b.x <= 0))
                    continue;
                const double t = a.x / (a.x - b.x);
                hits[n++] = {a.z + t * (b.z - a.z), a.y + t * (b.y - a.y)};
            }
            if (n != 2)
                continue;
            std::sort(hits.begin(), hits.end());
            const auto [a, h] = hits[0];
            const auto [b, k] = hits[1];
            if (b - a <= 1e-8)
                continue;
            spans.push_back(hits);
            const double error = std::abs((h * b - k * a) / (b - a) - point.y);
            if (a <= 0 && b >= 0 && error < best_error) {
                best_error = error;
                best = hits;
            }
        }
        if (!best)
            return {};
        CrossSection result;
        for (unsigned i = 0; i < 2; ++i) {
            const int sign = i ? 1 : -1;
            auto tip = (*best)[i];
            while (true) {
                auto next = tip;
                for (const auto& span : spans) {
                    const auto join = span[1 - i], end = span[i];
                    const double advance = sign * (end.first - tip.first);
                    if (std::abs(join.first - tip.first) < .03 && std::abs(join.second - tip.second) < .05 &&
                        advance > .00001 && std::abs(end.second - tip.second) < advance * .5 + .005 &&
                        sign * (end.first - next.first) > 0)
                        next = end;
                }
                if (next == tip)
                    break;
                tip = next;
            }
            result[i] = {point.x - dz * tip.first, tip.second, point.z + dx * tip.first};
        }
        return result;
    }
};

Vertex quantize(Point p) {
    return {round_even(p.x), round_even(p.y), round_even(p.z)};
}

std::array<CrossSection, stations> road_edges(const Route& route, const RoadMesh& mesh) {
    std::array<CrossSection, stations> result;
    std::array<Point, stations> centers;
    std::array<bool, stations> found{};
    for (unsigned i = 0; i < stations; ++i) {
        const double t = double(i) / stations;
        centers[i] = route.sample(t);
        const auto a = route.sample(t - 1.0 / stations), b = route.sample(t + 1.0 / stations);
        const double dx = b.x - a.x, dz = b.z - a.z, length = std::hypot(dx, dz);
        const Point tangent = route.unrotate({dx / length, 0, dz / length});
        const auto section = mesh.section(route.source(centers[i]), tangent.x, tangent.z);
        if (section) {
            found[i] = true;
            for (unsigned side = 0; side < 2; ++side)
                result[i][side] = route.transform((*section)[1 - side]);
        }
    }
    for (unsigned i = 0; i < stations; ++i) {
        if (found[i])
            continue;
        unsigned nearest = 0, best = stations;
        for (unsigned j = 0; j < stations; ++j) {
            const unsigned distance = std::min((stations + j - i) % stations, (stations + i - j) % stations);
            if (found[j] && distance < best) {
                nearest = j;
                best = distance;
            }
        }
        require(best < stations, "No WDC road cross sections found.");
        for (unsigned side = 0; side < 2; ++side) {
            const auto c = centers[i], e = result[nearest][side], n = centers[nearest];
            result[i][side] = {c.x + e.x - n.x, c.y + e.y - n.y, c.z + e.z - n.z};
        }
        found[i] = true;
    }
    // Trim just the offending inside edge when a junction or hairpin folds the
    // fixed 452-station collision strip. Test the rounded game coordinates.
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        bool repaired = false;
        for (unsigned i = 0; i < stations; ++i) {
            const unsigned j = (i + 1) % stations;
            for (unsigned side = 0; side < 2; ++side) {
                const unsigned edge = side ? j : i, target = side ? i : j;
                const auto a = quantize(result[edge][side]), b = quantize(result[edge][1 - side]);
                auto& p = result[target][side];
                if (cross(a, b, quantize(p)) < 0)
                    continue;
                const auto c = centers[target];
                auto interpolate = [&](double t) {
                    return Point{c.x + t * (p.x - c.x), c.y + t * (p.y - c.y), c.z + t * (p.z - c.z)};
                };
                double low = 0, high = 1;
                for (unsigned n = 0; n < 18; ++n) {
                    const double t = (low + high) / 2;
                    if (cross(a, b, quantize(interpolate(t))) < 0)
                        low = t;
                    else
                        high = t;
                }
                p = interpolate(low);
                repaired = true;
            }
        }
        if (!repaired)
            return result;
    }
    throw std::runtime_error("Cannot triangulate the WDC road strip.");
}

void build_course(const Route& route, Course& course, const RoadMesh& mesh, Bytes header, bool reverse) {
    const auto edges = road_edges(route, mesh);
    std::array<std::array<int32_t, 2>, track_rows> scenery_origins;
    for (unsigned row = 0; row < track_rows; ++row) {
        const Point origin = route.row_origin(row);
        scenery_origins[row] = {static_cast<int32_t>(origin.x), static_cast<int32_t>(origin.z)};
    }
    const SurfaceColours surface(course.scene, scenery_origins);
    std::array<Vertex, (stations + 1) * 2> vertices;
    for (unsigned row = 0; row < track_rows; ++row) {
        const Point origin = route.row_origin(row);
        const int ox = static_cast<int>(origin.x), oz = static_cast<int>(origin.z);
        const int low_x = std::clamp(ox, -32767, 32767), low_z = std::clamp(oz, -32767, 32767);
        put(course.row_origins, row * 4, low_x, 2);
        put(course.row_origins, row * 4 + 2, low_z, 2);
        put(course.row_residuals, row * 8, ox - low_x, 4);
        put(course.row_residuals, row * 8 + 4, oz - low_z, 4);
        const unsigned start = (row * stations + track_rows / 2) / track_rows;
        const unsigned end = ((row + 1) * stations + track_rows / 2) / track_rows;
        for (unsigned i = start; i <= end; ++i) {
            for (unsigned side = 0; side < 2; ++side) {
                const Vertex world = quantize(edges[i % stations][side]);
                vertices[i * 2 + side] = world;
                const int x = world.x - static_cast<int>(origin.x), z = world.z - static_cast<int>(origin.z);
                require(std::abs(x) <= 32767 && std::abs(z) <= 32767 && std::abs(world.y) <= 32767,
                        "A WDC segment exceeds the game's coordinate range.");
                const unsigned at = ((i + row) * 2 + side) * 16;
                put(course.vertices, at, x, 2);
                put(course.vertices, at + 2, world.y, 2);
                put(course.vertices, at + 4, z, 2);
                // The game blends the two edge colours across the road. Sample
                // a quarter of the way in, clear of the verge shading.
                const Point near = edges[i % stations][side], far = edges[i % stations][1 - side];
                const auto rgb = surface.at(std::lerp(near.x, far.x, .25), std::lerp(near.y, far.y, .25),
                                            std::lerp(near.z, far.z, .25));
                // Circuit 1's open-road grey where no WDC road lies beneath.
                const uint32_t colour = !rgb ? (i % 2 ? 0x555a62ff : 0x6e737bff) :
                    uint32_t{(*rgb)[0]} << 24 | uint32_t{(*rgb)[1]} << 16 | uint32_t{(*rgb)[2]} << 8 | 0xff;
                put(course.vertices, at + 12, colour, 4);
            }
        }
    }
    auto face = [&](unsigned ordinal) -> std::array<Vertex, 3> {
        const unsigned a = ordinal & ~1u, b = a + 1, c = (a + 2) % (2 * stations), d = c + 1;
        if (ordinal % 2 == 0)
            return {vertices[a], vertices[b], vertices[c]};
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
        // WDC 0x80031920 reads two XYZ markers per car, taking their
        // midpoint for position and their transverse axis for orientation.
        const size_t pos = 0x174 + (i ^ (reverse ? 8 : 0)) * 24;
        const Point left = read_point(header, pos), right = read_point(header, pos + 12);
        const Point p = route.transform({(left.x + right.x) / 2, (left.y + right.y) / 2, (left.z + right.z) / 2});
        const Point direction = route.rotate({right.z - left.z, 0, left.x - right.x});
        // The Lamborghini constructor adds a half-turn for its reverse bank.
        const int heading =
            (round_even(std::atan2(direction.x, direction.z) * 180 / std::numbers::pi) + (i >= 8 ? 180 : 360)) % 360;
        Vertex spawn = quantize(p);
        unsigned seed = 2 * stations;
        double best_error = std::numeric_limits<double>::infinity(), progress = 0;
        for (unsigned j = 0; j < 2 * stations; ++j) {
            const auto [a, b, c] = face(j);
            const auto first = cross(b, c, spawn), second = cross(c, a, spawn), third = cross(a, b, spawn);
            if (first > 0 || second > 0 || third > 0)
                continue;
            const double det = static_cast<double>(first + second + third);
            const double y = (first * a.y + second * b.y + third * c.y) / det;
            const double error = std::abs(p.y - y);
            if (error < best_error) {
                best_error = error;
                seed = j;
                spawn.y = round_even(y);
                progress = j / 2 + (j % 2 ? second + third : third) / det;
            }
        }
        require(seed < 2 * stations, "A WDC starting grid falls outside the imported road.");
        const int waypoint = static_cast<int>(progress * 250 / stations) % 250;
        const std::array<int, 7> values{
            spawn.x, spawn.y, spawn.z, heading, static_cast<int>(seed), waypoint <= 17 ? 36 : waypoint <= 215 ? 37 : 38,
            waypoint};
        for (unsigned field = 0; field < values.size(); ++field)
            put(course.grid, i * 28 + field * 4, values[field], 4);
    }

    std::array<double, 80 * 80> distances;
    distances.fill(2);
    course.map_percent = static_cast<uint8_t>(route.minimap_percent());
    const double scale = 0.061 * 78 / 8000 * (course.map_percent / 100.0);
    for (unsigned i = 0; i < stations; ++i) {
        const auto p = route.sample(double(i) / stations);
        const double u = 39 + p.x * scale, v = 39 - p.z * scale;
        for (int y = std::max(0, static_cast<int>(std::ceil(v - 1.5))); y < 80 && y <= v + 1.5; ++y)
            for (int x = std::max(0, static_cast<int>(std::ceil(u - 1.5))); x < 80 && x <= u + 1.5; ++x)
                distances[y * 80 + x] = std::min(distances[y * 80 + x], std::hypot(x - u, y - v));
    }
    for (size_t i = 0; i < distances.size(); ++i) {
        const double coverage = std::clamp(1.5 - distances[i], 0.0, 1.0);
        if (coverage > 0)
            course.minimap[i / 2] |= (2 * round_even(7 * coverage) + 1) << (i % 2 == 0 ? 4 : 0);
    }
}

class CacheStream {
    std::istream* input;
    std::ostream* output;
    XXH3_state_t hash{};

    void bytes(uint8_t* data, size_t size) {
        if (!size) return;
        if (input) require(bool(input->read(reinterpret_cast<char*>(data), size)), "Incomplete WDC cache.");
        if (output) output->write(reinterpret_cast<const char*>(data), size);
        XXH3_128bits_update(&hash, data, size);
    }
    unsigned number(unsigned value) {
        std::array<uint8_t, 4> raw{};
        put(raw, 0, value, 4);
        bytes(raw.data(), 4);
        return integer(raw, 0);
    }
    void blob(std::vector<uint8_t>& data, unsigned limit) {
        auto size = number(data.size());
        require(size <= limit, "Invalid WDC texture data length.");
        if (input) data.resize(size);
        bytes(data.data(), size);
    }
public:
    CacheStream(std::istream* in, std::ostream* out, bool enabled) : input(in), output(out) {
        XXH3_128bits_reset_withSeed(&hash, enabled);
    }
    XXH128_canonical_t checksum() const {
        XXH128_canonical_t result;
        XXH128_canonicalFromHash(&result, XXH3_128bits_digest(&hash));
        return result;
    }
    void frames(MaterialFrames& frames, size_t stride) {
        const size_t count = number(frames.times.size());
        require(count <= 256 && (!count || stride), "Invalid WDC animation frame count.");
        if (!count) return;
        frames.flags = number(frames.flags);
        require(frames.flags <= 31, "Invalid WDC animation flags.");
        if (input) frames.times.resize(count);
        for (auto& t : frames.times) {
            t = std::bit_cast<float>(number(std::bit_cast<uint32_t>(t)));
            require(std::isfinite(t), "Invalid WDC animation time.");
        }
        require(std::is_sorted(frames.times.begin(), frames.times.end()), "Unordered WDC animation frames.");
        if (input) frames.pixels.resize(count * stride);
        require(frames.pixels.size() == count * stride, "Invalid WDC animation dimensions.");
        bytes(frames.pixels.data(), frames.pixels.size());
    }
    void actor_data(Scene& scene) {
        auto scalar = [&](float& value) {
            value = std::bit_cast<float>(number(std::bit_cast<uint32_t>(value)));
            require(std::isfinite(value) && std::abs(value) < 10000000.f, "Invalid WDC object transform.");
        };
        for (auto& coord : scene.actor_origin) scalar(coord);
        const size_t count = number(scene.actor_joints.size());
        require(count <= 1024, "Invalid WDC object joint count.");
        if (input) scene.actor_joints.resize(count);
        for (size_t i = 0; i < count; ++i) {
            auto& joint = scene.actor_joints[i];
            joint.parent = std::bit_cast<int32_t>(number(std::bit_cast<uint32_t>(joint.parent)));
            require(joint.parent == -1 || (joint.parent >= 0 && size_t(joint.parent) < i), "Invalid WDC object hierarchy.");
            for (auto& component : joint.pose) scalar(component);
            joint.flags = number(joint.flags);
            require(joint.flags <= 31, "Invalid WDC object animation flags.");
            const size_t frames = number(joint.times.size());
            require(frames <= 8192, "Invalid WDC object animation length.");
            if (input) {
                joint.times.resize(frames);
                joint.keys.resize(frames);
            }
            require(joint.keys.size() == frames, "Missing WDC object animation poses.");
            for (auto& t : joint.times) scalar(t);
            require(std::is_sorted(joint.times.begin(), joint.times.end()), "Unordered WDC object animation.");
            for (auto& pose : joint.keys)
                for (auto& component : pose) scalar(component);
        }
    }
    void course(Course& course) {
        bytes(reinterpret_cast<uint8_t*>(static_cast<CourseGeometry*>(&course)), sizeof(CourseGeometry));
        auto& scene = course.scene;
        const auto count = number(scene.textures.size());
        require(count <= 4096, "Invalid WDC texture count.");
        if (input) scene.textures.resize(count);
        for (auto& t : scene.textures) {
            blob(t.texels, 4096);
            blob(t.palette, 512);
            frames(t.texel_frames, t.texels.size());
            frames(t.palette_frames, t.palette.size());
            for (auto field : {&t.load_block, &t.load_tlut, &t.tile_w0, &t.tile_w1, &t.size_w0, &t.size_w1,
                               &t.combine_w0, &t.combine_w1, &t.primitive, &t.environment})
                *field = number(*field);
            require(valid_material(t), "Invalid WDC texture commands.");
        }
        const auto instances = number(scene.billboard_pivots.size());
        require(instances <= 4096, "Invalid WDC billboard count.");
        if (input) scene.billboard_pivots.resize(instances);
        for (auto& pivot : scene.billboard_pivots) {
            for (auto& axis : pivot) {
                axis = std::bit_cast<int32_t>(number(std::bit_cast<uint32_t>(axis)));
                require(std::abs(int64_t{axis}) < 2000000, "Invalid WDC billboard position.");
            }
        }
        actor_data(scene);
        const auto faces = number(scene.triangles.size());
        require(faces && faces <= 200000, "Invalid WDC triangle count.");
        if (input) scene.triangles.resize(faces);
        // The cache is local to little-endian desktop and Android targets.
        // Store the texture and row separately so compiler padding stays out of the file.
        static_assert(sizeof(SceneVertex) == 20 && std::endian::native == std::endian::little);
        constexpr size_t vertices_size = 3 * sizeof(SceneVertex);
        constexpr size_t record_size = 5 + vertices_size;
        std::vector<uint8_t> data(faces * record_size);
        auto visit = [&](bool decode) {
            size_t pos = 0;
            for (auto& tri : scene.triangles) {
                if (decode) {
                    tri.texture = integer(data, pos, 2);
                    tri.row = data[pos + 2];
                    tri.billboard = integer(data, pos + 3, 2);
                    std::memcpy(tri.vertices.data(), data.data() + pos + 5, vertices_size);
                } else {
                    put(data, pos, tri.texture, 2);
                    data[pos + 2] = tri.row;
                    put(data, pos + 3, tri.billboard, 2);
                    std::memcpy(data.data() + pos + 5, tri.vertices.data(), vertices_size);
                }
                require(tri.row <= actors_row && (tri.texture == untextured || tri.texture < count), "Invalid WDC scenery sector or texture.");
                if (tri.row == actors_row)
                    require(tri.billboard && tri.billboard <= scene.actor_joints.size(), "Invalid WDC object joint.");
                else
                    require(tri.billboard <= instances && (!tri.billboard || tri.row < sky_row), "Invalid WDC billboard index.");
                pos += record_size;
            }
        };
        if (output) visit(false);
        bytes(data.data(), data.size());
        if (input) visit(true);
    }
};

std::filesystem::path cache_directory(const std::filesystem::path& profile) {
    return profile / "mod_config" / "wdc";
}

std::string publish(const std::filesystem::path& directory, Catalog& catalog, bool enabled) {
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
    XXH128_canonical_t hash{};
    out.write(cache_magic.data(), cache_magic.size());
    out.put(enabled ? 1 : 0);
    out.write(reinterpret_cast<const char*>(&hash), sizeof(hash));
    try {
        CacheStream stream(nullptr, &out, enabled);
        for (auto& course : catalog) stream.course(course);
        hash = stream.checksum();
        out.seekp(cache_magic.size() + 1);
        out.write(reinterpret_cast<const char*>(&hash), sizeof(hash));
    } catch (...) {
        out.close();
        fs::remove(source, ec);
        fs::remove(staging, ec);
        throw;
    }
    out.close();
    std::string error;
    const bool saved = out && file::atomic_replace(source, directory / cache_filename, error);
    fs::remove(source, ec);
    fs::remove(staging, ec);
    return saved ? std::string{} : "Could not save courses in the game profile. Check that the folder is writable.";
}

bool valid(const Course& course) {
    if (!course.map_percent || course.map_percent > 100) return false;
    for (size_t at=0; at<course.row_residuals.size(); at+=4)
        if (std::abs(int64_t{static_cast<int32_t>(integer(course.row_residuals,at))}) > 250000) return false;
    const auto end = std::find(course.title.begin(), course.title.end(), '\0');
    if (end == course.title.begin() || end == course.title.end() ||
        !std::all_of(course.title.begin(), end, [](char c) { return c == ' ' || (c >= 'A' && c <= 'Z'); })) return false;
    for (unsigned i = 0; i < spawn_count; ++i) {
        const size_t at = i * 28;
        for (size_t coordinate = 0; coordinate < 12; coordinate += 4)
            if (std::abs(int64_t{static_cast<int32_t>(integer(course.grid, at + coordinate))}) > (coordinate == 4 ? 32767 : 250000)) return false;
        const uint32_t region = integer(course.grid, at + 20);
        if (integer(course.grid, at + 12) >= 360 || integer(course.grid, at + 16) >= 2 * stations ||
            region < 36 || region > 38 || integer(course.grid, at + 24) >= 250) return false;
    }
    for (size_t i = 0; i < course.waypoints.size(); i += 4)
        if (!(std::abs(std::bit_cast<float>(integer(course.waypoints, i))) <= 2500.0f)) return false;
    return true;
}

constexpr double surface_cell = 1024;
// Imported collision follows the visible road surface to within a metre.
constexpr double surface_height_gap = 200;
int surface_index(double coordinate) { return static_cast<int>(std::floor(coordinate / surface_cell)); }

} // namespace

SurfaceColours::SurfaceColours(const Scene& scene, std::span<const std::array<int32_t, 2>> row_origins) {
    for (const auto& triangle : scene.triangles) {
        // The sky, billboards and moving objects are never the road surface.
        if (triangle.billboard || triangle.row >= row_origins.size()) continue;
        const auto [ox, oz] = row_origins[triangle.row];
        std::array<Corner, 3> corners;
        for (size_t k = 0; k < corners.size(); ++k) {
            const auto& v = triangle.vertices[k];
            corners[k] = {double(v.x) + ox, double(v.y), double(v.z) + oz, {v.r, v.g, v.b}};
        }
        const auto [left, right] = std::minmax({corners[0].x, corners[1].x, corners[2].x});
        const auto [near, far] = std::minmax({corners[0].z, corners[1].z, corners[2].z});
        const auto id = static_cast<uint32_t>(triangles.size());
        for (int x = surface_index(left); x <= surface_index(right); ++x)
            for (int z = surface_index(near); z <= surface_index(far); ++z) cells[{x, z}].push_back(id);
        triangles.push_back(corners);
    }
}

std::optional<std::array<uint8_t, 3>> SurfaceColours::at(double x, double y, double z) const {
    const auto cell = cells.find({surface_index(x), surface_index(z)});
    if (cell == cells.end()) return {};
    std::optional<std::array<uint8_t, 3>> colour;
    double nearest = surface_height_gap;
    for (const uint32_t id : cell->second) {
        const auto& [a, b, c] = triangles[id];
        const double area = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
        if (area == 0) continue;
        const double wa = ((b.z - c.z) * (x - c.x) + (c.x - b.x) * (z - c.z)) / area;
        const double wb = ((c.z - a.z) * (x - c.x) + (a.x - c.x) * (z - c.z)) / area;
        const double wc = 1 - wa - wb;
        if (wa < 0 || wb < 0 || wc < 0) continue;
        const double gap = std::abs(wa * a.y + wb * b.y + wc * c.y - y);
        if (gap > nearest || (colour && gap == nearest)) continue;
        nearest = gap;
        colour.emplace();
        for (size_t k = 0; k < colour->size(); ++k)
            (*colour)[k] = static_cast<uint8_t>(std::lround(wa * a.rgb[k] + wb * b.rgb[k] + wc * c.rgb[k]));
    }
    return colour;
}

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
            const size_t record = 0x97134 + 80*i;
            const size_t city = 0x91550 + 68*integer(rom, record);
            const size_t start = integer(rom, city+20);
            const auto archive = slice(rom, start, integer(rom, city+24)-start);
            auto header = unpack(archive);
            initialize_material_frames(archive, header);
            Route route(read_path(rom, i, course, archive, header));
            const auto layout = integer(rom, record+16);
            course.scene = build_scene(archive, header, layout, route);
            build_course(route, course, RoadMesh(archive, header, layout), header, rom[record+12] != 0);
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
    if (!in || in.tellg() < static_cast<std::streamoff>(header_size) || in.tellg() > 512 * 1024 * 1024) return {State::Invalid, {}};
    in.seekg(0);
    auto magic = cache_magic;
    in.read(magic.data(), magic.size());
    const int enabled = in.get();
    XXH128_canonical_t hash;
    in.read(reinterpret_cast<char*>(&hash), sizeof(hash));
    auto catalog = std::make_unique<Catalog>();
    if (magic != cache_magic || (enabled != 0 && enabled != 1)) return {State::Invalid, {}};
    try {
        CacheStream stream(&in, nullptr, enabled != 0);
        for (auto& course : *catalog) {
            stream.course(course);
            if (!valid(course)) return {State::Invalid, {}};
        }
        const auto actual = stream.checksum();
        if (!XXH128_isEqual(XXH128_hashFromCanonical(&hash), XXH128_hashFromCanonical(&actual)) ||
            in.peek() != std::char_traits<char>::eof()) return {State::Invalid, {}};
    } catch (const std::exception&) {
        return {State::Invalid, {}};
    }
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
