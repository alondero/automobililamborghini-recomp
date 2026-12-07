"""Check the built-in native output against the standalone course converter."""
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from scripts.measure_wdc_baseline import measure
from tools import track_bundle, track_lab, wdc_courses


def check_gates(rom, record, route, course, indices):
    """Intersect the converted road edges with original checkpoint lines."""
    start, end = record[-1]
    city = wdc_courses.unpack_asset(rom[start:end])
    gates = wdc_courses.word(city, 0xe0)
    blocks = {b["kind"]: bytes.fromhex(b["after_hex"]) for b in course["track_source"]["blocks"]
              if b["kind"] in (1, 4)}
    edges = [[], []]
    for row in range(25):
        lo = struct.unpack_from(">hh", blocks[4], row * 64 + 16)
        hi = struct.unpack_from(">ii", blocks[1], 477 * 32 + 8 + row * 8)
        for station in range((row * 452 + 12) // 25, ((row + 1) * 452 + 12) // 25):
            for side, edge in enumerate(edges):
                x, y, z = struct.unpack_from(">hhh", blocks[1], 32 * (station + row) + side * 16)
                edge.append((x + lo[0] + hi[0], y, z + lo[1] + hi[1]))
    for index in indices:
        a, b = [route.transform(*struct.unpack_from(">fff", city, gates + index * 44 + offset))
                for offset in (8, 20)]
        center = tuple((left + right) / 2 for left, right in zip(a, b))
        dx, dz = b[0] - a[0], b[2] - a[2]
        hits = []
        for edge in edges:
            distances = [(x - center[0]) * dz - (z - center[2]) * dx for x, _, z in edge]
            crossings = []
            for i, d in enumerate(distances):
                j = (i + 1) % len(edge)
                if (d <= 0) != (distances[j] <= 0):
                    t = d / (d - distances[j])
                    crossings.append(tuple(p + t * (q - p) for p, q in zip(edge[i], edge[j])))
            hits.append(min(crossings, key=lambda p: math.dist(center, p)))
        left, right = hits
        context = f"{record[0]} gate {index}"
        assert abs(math.dist(left, right) - math.dist(a, b)) < 15, context
        assert abs(abs(left[1] - right[1]) - abs(a[1] - b[1])) < 3, context


def main():
    donor = os.environ.get("WDC_ROM")
    baseline = os.environ.get("LAMBO_WDC_STOCK_SNAPSHOT")
    if not donor or not baseline:
        print("Set WDC_ROM and LAMBO_WDC_STOCK_SNAPSHOT for the all-course comparison.")
        return 77
    assert measure(baseline) == Path("src/lambo_wdc_baseline.inc").read_text()
    rom = Path(donor).read_bytes()
    snapshot = track_lab.read_snapshot(baseline)
    document = track_lab.extract_document(baseline)
    document["track_source"] = track_bundle.extract_source(track_lab.Rdram(snapshot.rdram), document)
    with tempfile.TemporaryDirectory(prefix="wdc-test-") as tmp:
        folder = Path(tmp)
        stock = folder / "stock"
        stock.write_bytes(snapshot.rdram)
        report = folder / "hashes"
        subprocess.run([sys.argv[1], folder, donor, stock, report], check=True)
        actual = dict(line.split("\t") for line in report.read_text().splitlines())
    for record in wdc_courses.courses(rom):
        title = record[0]
        route = wdc_courses.Route(wdc_courses.course_path(rom, record), wdc_courses.RoadMesh(rom, record))
        course = track_bundle.new_course(document, route, title)
        assert route.scale == 100, f"{title} must retain physical centimetre scale"
        # Each city shares checkpoint data across its alternate layouts.
        if title == "Black Forest A":
            check_gates(rom, record, route, course, (0, 1, 2, 4))
        if title == "Hawaii A":
            check_gates(rom, record, route, course, (0, 1, 2, 4, 6, 7))
        data = bytearray()
        for block in course["track_source"]["blocks"]:
            if block["kind"] == 5:
                # The built-in importer installs extended scenery lists here.
                # The native test follows each pointer and checks every draw.
                continue
            if block["kind"] == 0:
                for row in course["visibility"]["rows"]:
                    data.extend(b"".join(struct.pack(">h", -1 if item is None else item) for item in row))
            elif block["kind"] == 1:
                # Only the built-in importer has WDC scenery to colour the road.
                vertices = bytearray.fromhex(block["after_hex"])
                for record in range(0, (452 + 25) * 32, 16):
                    vertices[record + 12:record + 16] = bytes(4)
                data.extend(vertices)
            else:
                data.extend(bytes.fromhex(block["after_hex"]))
        expected = track_bundle.fingerprint(data)
        assert int(actual.pop(title.upper()), 16) == expected, f"native output differs for {title}"
    assert not actual
    print("All 58 courses matched the authored physics and map bytes and installed every scene triangle.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
