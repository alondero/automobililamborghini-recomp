"""Read the course paths from a verified USA World Driver Championship cartridge."""
from bisect import bisect_right
from collections import defaultdict
import hashlib
import math
import struct
import zlib

USA_SHA256 = "e8e3734c5d2453c3a4bc940862545e2b84bdd65299e432548276fd71bccdfd97"


def word(data, offset):
    return struct.unpack_from(">I", data, offset)[0]


def unpack_asset(data):
    end, size = struct.unpack_from(">II", data)
    if end > len(data):
        raise ValueError("Truncated WDC asset")
    result = bytearray()
    offset = 8
    while offset < end:
        length = word(data, offset)
        start = offset + 4
        if start + length > end:
            raise ValueError("Truncated WDC compressed block")
        result.extend(zlib.decompress(data[start:start + length]))
        offset = (start + length + 1) & ~1
    if len(result) != size:
        raise ValueError("Incorrect WDC asset length")
    return result


def courses(rom):
    if hashlib.sha256(rom).hexdigest() != USA_SHA256:
        raise ValueError("Expected the USA World Driver Championship .z64")
    # The WDC warp catalog uses 80-byte course and 68-byte city records.
    for i in range(58):
        record = 0x97134 + 80 * i
        city = 0x91550 + 68 * word(rom, record)
        name = word(rom, city) - 0x80000000 + 0xc00
        location = rom[name:rom.index(0, name)].decode("ascii")
        layout = word(rom, record + 16)
        reverse = bool(rom[record + 12])
        title = f"{location} {'ABC'[layout]}{'R' if reverse else ''}"
        yield title, layout, reverse, struct.unpack_from(">II", rom, city + 20)


def course_path(rom, course):
    title, layout, reverse, (start, end) = course
    city = memoryview(rom)[start:end]
    header = unpack_asset(city)
    base = word(city, 0)
    table = word(header, 0x64)
    layout_table = word(header, 0x54)
    group = word(header, layout_table + 4 * layout)
    count, indices = struct.unpack_from(">II", header, group)
    sections = {}
    for (index,) in struct.iter_unpack(">H", header[indices:indices + 2 * count]):
        first, last, offset = struct.unpack_from(">III", header, table + 12 * index)
        section = unpack_asset(city[base + first:base + last])
        # The descriptor points into the header. Variable link data
        # can precede it. XYZ begins each 24-byte sample at header + 40.
        n = word(section, offset + 8) + 1
        points = [struct.unpack_from(">fff", section, offset + 40 + 24 * j)
                  for j in range(n)]
        sections[index] = points
    # Sort by the actual shared endpoints. Begin at the forward starting grid.
    spawn = struct.unpack_from(">fff", header, 0x174)
    first = min(sections, key=lambda i: math.dist(sections[i][0], spawn))
    points = sections.pop(first)
    while sections:
        following = min(sections, key=lambda i: math.dist(points[-1], sections[i][0]))
        part = sections.pop(following)
        if math.dist(points[-1], part[0]) > 1:
            raise ValueError(f"{title} has a disconnected route at section {following}")
        points.extend(part[1:])
    if math.dist(points[-1], points[0]) > 1:
        raise ValueError(f"{title} route does not close")
    points.pop()
    return [points[0], *reversed(points[1:])] if reverse else points


class RoadMesh:
    """Spatial index of the city collision triangles in WDC planar X/Y and height."""

    def __init__(self, rom, course):
        start, end = course[-1]
        city = memoryview(rom)[start:end]
        header = unpack_asset(city)
        base = word(city, 0)
        directory = word(header, 0x30)
        layout_table = word(header, 0x28)
        if course[1] >= word(header, 0x2c):
            raise ValueError("Invalid WDC collision layout")
        group = word(header, layout_table + 4 * course[1])
        section_count, indices = struct.unpack_from(">II", header, group)
        self.starts = [
            struct.unpack_from(">6f", header, 0x174 + (i ^ (8 if course[2] else 0)) * 24) for i in range(16)
        ]
        self.grid = defaultdict(list)
        for (index,) in struct.iter_unpack(">H", header[indices:indices + 2 * section_count]):
            if index >= word(header, 0x24):
                raise ValueError("Invalid WDC collision section index")
            first, last, offset = struct.unpack_from(">3I", header, directory + index * 12)
            data = unpack_asset(city[base + first : base + last])
            faces, count, vertices, size = struct.unpack_from(">4I", data, offset)
            points = [struct.unpack_from(">fff", data, vertices + j * 20) for j in range(size)]
            for j in range(count):
                triangle = [points[k] for k in struct.unpack_from(">3H", data, faces + j * 10)]
                xs, zs, _ = zip(*triangle)
                # Include neighbors across seams and shoulders near a route sample.
                for x in range(math.floor(min(xs) / 32) - 1, math.floor(max(xs) / 32) + 2):
                    for z in range(math.floor(min(zs) / 32) - 1, math.floor(max(zs) / 32) + 2):
                        self.grid[x, z].append(triangle)

    def section(self, point, dx, dz):
        x, z, height = point
        intervals = []
        for triangle in self.grid[math.floor(x / 32), math.floor(z / 32)]:
            coords = [((a - x) * dx + (b - z) * dz, (b - z) * dx - (a - x) * dz, y) for a, b, y in triangle]
            hits = []
            for a, b in zip(coords, coords[1:] + coords[:1]):
                if (a[0] <= 0) != (b[0] <= 0):
                    t = a[0] / (a[0] - b[0])
                    hits.append((a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])))
            if len(hits) == 2:
                hits.sort()
                if hits[1][0] - hits[0][0] > 1e-8:
                    intervals.append(hits)

        def center_error(interval):
            (a, h), (b, k) = interval
            return abs((h * b - k * a) / (b - a) - height)

        containing = [span for span in intervals if span[0][0] <= 0 <= span[1][0]]
        if not containing:
            return None
        ends = list(min(containing, key=center_error))
        # Follow contiguous floor triangles out to each road edge. Matching
        # heights prevents crossing to a different deck at an overpass.
        for side, sign in enumerate((-1, 1)):
            while True:
                distance, y = ends[side]
                candidates = []
                for span in intervals:
                    join, tip = span[1 - side], span[side]
                    advance = sign * (tip[0] - distance)
                    if (
                        abs(join[0] - distance) < 0.03
                        and abs(join[1] - y) < 0.05
                        and advance > 0.00001
                        and abs(tip[1] - y) < advance * 0.5 + 0.005
                    ):
                        candidates.append(tip)
                if not candidates:
                    break
                ends[side] = max(candidates, key=lambda p: p[0] * sign)
        return ends


class Route:
    """Closed, arc-length sampled path in Lamborghini X/Y-up/Z coordinates."""

    def __init__(self, points, mesh=None):
        xs, zs, heights = zip(*points)
        self.cx, self.cz = (max(xs) + min(xs)) / 2, (max(zs) + min(zs)) / 2
        span = max(max(xs) - min(xs), max(zs) - min(zs))
        self.scale = 100
        self.map_percent = min(100, math.floor(124000 / span))
        self.local_coordinates = span + 32 > 635
        self.mesh = mesh
        self.bottom = min(heights)
        self.points = [self.transform(x, z, y) for x, z, y in points]
        self.points.append(self.points[0])
        self.distance = [0.0]
        for a, b in zip(self.points, self.points[1:]):
            self.distance.append(self.distance[-1] + math.hypot(b[0] - a[0], b[2] - a[2]))
        self.length = self.distance[-1]

    def transform(self, x, z, y):
        return (self.cx - x) * 100, (y - self.bottom) * 100, (z - self.cz) * 100

    def grid_position(self, slot, faces, points):
        ax, az, ay, bx, bz, by = self.mesh.starts[slot]
        x, y, z = self.transform((ax + bx) / 2, (az + bz) / 2, (ay + by) / 2)
        x, z = round(x), round(z)
        dx, dz = bz - az, ax - bx
        # The game adds 180 degrees when instantiating the reverse grid.
        heading = (round(math.degrees(math.atan2(-dx, dz))) + (180 if slot >= 8 else 0)) % 360
        candidates = []
        for ordinal, face in enumerate(faces):
            vertices = [points[j] for j in face]
            weights = [
                (q[0] - p[0]) * (z - p[2]) - (q[2] - p[2]) * (x - p[0])
                for p, q in zip(vertices[1:] + vertices[:1], vertices[2:] + vertices[:2])
            ]
            if max(weights) > 0:
                continue
            det = sum(weights)
            height = sum(w * p[1] for w, p in zip(weights, vertices)) / det
            along = (weights[2] + (weights[1] if ordinal % 2 else 0)) / det
            waypoint = int((ordinal // 2 + along) * 500 / len(faces)) % 250
            candidates.append((abs(height - y), ordinal, round(height), waypoint))
        if not candidates:
            raise ValueError("A WDC starting grid falls outside the imported road")
        _, ordinal, height, waypoint = min(candidates)
        return x, height, z, heading, ordinal, waypoint

    def row_origin(self, row, rows):
        if not self.local_coordinates:
            return 0, 0
        x, _, z = self.sample((row + 0.5) / rows)
        return round(x), round(z)

    def edges(self, fraction, half_width):
        if self.mesh is None:
            return self.sample(fraction, -half_width), self.sample(fraction, half_width)
        x, y, z = self.sample(fraction)
        p = self.cx - x / 100, self.cz + z / 100, self.bottom + y / 100
        prev = self.sample(fraction - 1 / 452)
        following = self.sample(fraction + 1 / 452)
        dx, dz = following[0] - prev[0], following[2] - prev[2]
        length = math.hypot(dx, dz)
        dx, dz = dx / length, dz / length
        dx = -dx
        ends = self.mesh.section(p, dx, dz)
        if ends is None:
            return None
        return [self.transform(p[0] - dz * t, p[1] + dx * t, height) for t, height in reversed(ends)]

    def sample(self, fraction, offset=0):
        distance = (fraction % 1) * self.length
        i = bisect_right(self.distance, distance) - 1
        a, b = self.points[i : i + 2]
        span = self.distance[i + 1] - self.distance[i]
        t = (distance - self.distance[i]) / span
        x, y, z = (p + t * (q - p) for p, q in zip(a, b))
        if offset:
            # Left side of forward travel, matching the oval's outer edge.
            step = 1 / 452  # one Circuit 1 road cross-section
            px, _, pz = self.sample(fraction - step)
            nx, _, nz = self.sample(fraction + step)
            dx, dz = nx - px, nz - pz
            chord = math.hypot(dx, dz)
            # A parallel curve folds inside a turn when its offset exceeds
            # the bend radius. Taper the road locally at narrow hairpins.
            cross = abs((x - px) * (nz - z) - (z - pz) * (nx - x))
            if cross:
                radius = math.hypot(x - px, z - pz) * math.hypot(nx - x, nz - z) * chord / (2 * cross)
                offset = math.copysign(min(abs(offset), 0.4 * radius), offset)
            x -= offset * dz / chord
            z += offset * dx / chord
        return x, y, z

    def road_stations(self, count, half_width):
        centers = [self.sample(i / count) for i in range(count)]
        pairs = [self.edges(i / count, half_width) for i in range(count)]
        if not any(pairs):
            raise ValueError("No WDC road intersections")
        for i, pair in enumerate(pairs):
            if pair is None:
                # At a crack in the collision mesh use the nearest valid road
                # width and camber, translated onto this route station.
                j = min(
                    (j for j in range(count) if pairs[j]), key=lambda j: min((j - i) % count, (i - j) % count)
                )
                pairs[i] = [
                    tuple(c + e - n for c, e, n in zip(centers[i], edge, centers[j])) for edge in pairs[j]
                ]
        pairs = [list(pair) for pair in pairs]

        def cross(a, b, c):
            return (b[0] - a[0]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[0] - a[0])

        # The target strip has fixed topology. At an intersection or a tight
        # inside bend a measured edge may extend behind the preceding station.
        # Keep as much of that individual edge as the quantized triangle allows.
        for attempt in range(8):
            repaired = False
            for i in range(count):
                j = (i + 1) % count
                for target, side, edge in ((j, 0, i), (i, 1, j)):
                    a, b = pairs[edge] if side == 0 else reversed(pairs[edge])
                    a, b = tuple(map(round, a)), tuple(map(round, b))
                    point = pairs[target][side]
                    if cross(a, b, tuple(map(round, point))) < 0:
                        continue
                    center = centers[target]
                    low, high = 0.0, 1.0
                    for _ in range(18):
                        t = (low + high) / 2
                        q = tuple(round(v + t * (w - v)) for v, w in zip(center, point))
                        if cross(a, b, q) < 0:
                            low = t
                        else:
                            high = t
                    pairs[target][side] = tuple(v + low * (w - v) for v, w in zip(center, point))
                    repaired = True
            if not repaired:
                return pairs
        raise ValueError("Cannot triangulate the WDC road strip")
