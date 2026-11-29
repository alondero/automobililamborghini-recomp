"""Read the course paths from a verified USA World Driver Championship cartridge."""
from bisect import bisect_right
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


class Route:
    """Closed, arc-length sampled path in Lamborghini X/Y-up/Z coordinates."""

    def __init__(self, points):
        xs, zs, heights = zip(*points)
        cx, cz = (max(xs) + min(xs)) / 2, (max(zs) + min(zs)) / 2
        scale = 54000 / max(max(xs) - min(xs), max(zs) - min(zs))
        base_height = min(heights)
        self.points = [((x - cx) * scale, (y - base_height) * scale, (z - cz) * scale)
                       for x, z, y in points]
        self.points.append(self.points[0])
        self.distance = [0.0]
        for a, b in zip(self.points, self.points[1:]):
            self.distance.append(self.distance[-1] + math.hypot(b[0] - a[0], b[2] - a[2]))
        self.length = self.distance[-1]

    def sample(self, fraction, offset=0):
        distance = (fraction % 1) * self.length
        i = bisect_right(self.distance, distance) - 1
        a, b = self.points[i:i + 2]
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
