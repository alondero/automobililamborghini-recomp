"""Course-conversion invariants. Set WDC_ROM to exercise the USA catalog."""
import math
import os
from pathlib import Path
import struct
import unittest
from unittest.mock import patch
import zlib

from tools import track_bundle, wdc_courses
from tests.test_track_bundle import source_document


class WdcCourseTests(unittest.TestCase):
    def test_asset_chunks_have_individual_zlib_streams_and_even_padding(self):
        chunks = [b"first", b"second chunk"]
        payload = bytearray()
        for chunk in chunks:
            packed = zlib.compress(chunk)
            payload.extend(struct.pack(">I", len(packed)) + packed)
            if len(payload) % 2:
                payload.append(0)
        header = struct.pack(">II", 8 + len(payload), sum(map(len, chunks)))
        self.assertEqual(wdc_courses.unpack_asset(header + payload), b"".join(chunks))
        with self.assertRaises(ValueError):
            wdc_courses.unpack_asset(header + payload[:-1])

    def test_elevated_grid_road_route_and_map(self):
        points = [(100 * math.cos(i / 40), 80 * math.sin(i / 40), 5 * math.cos(i / 40))
                  for i in range(250)]
        route = wdc_courses.Route(points)
        doc = track_bundle.new_course(source_document(), route, "Test course")
        blocks = {(b["kind"], b["index"]): bytes.fromhex(b["after_hex"])
                  for b in doc["track_source"]["blocks"]}
        heights = [struct.unpack_from(">h", blocks[1, 0], 32*i + 2)[0] for i in range(452)]
        self.assertAlmostEqual(max(heights) - min(heights), 1000, delta=1)
        self.assertEqual(blocks[1, 0][:32], blocks[1, 0][452 * 32:453 * 32])
        self.assertTrue(any(blocks[9, 0]))
        for x, y, z, heading, seed, _, _ in struct.iter_unpack(">7i", blocks[8, 0]):
            self.assertGreaterEqual(heading, 0)
            self.assertLess(heading, 360)
            ids = struct.unpack_from(">3H", blocks[2, 0], seed * 16)
            a, b, c = (struct.unpack_from(">hhh", blocks[1, 0], i * 16) for i in ids)
            dx, dz = b[0] - a[0], b[2] - a[2]
            ex, ez = c[0] - a[0], c[2] - a[2]
            determinant = dx * ez - ex * dz
            u = ((x-a[0]) * ez - (z-a[2]) * ex) / determinant
            v = (dx * (z-a[2]) - dz * (x-a[0])) / determinant
            self.assertGreaterEqual(min(u, v, 1-u-v), -0.001)
            self.assertAlmostEqual(y, a[1] + u*(b[1]-a[1]) + v*(c[1]-a[1]), delta=1)

    def test_collision_mesh_uses_the_layout_section_index(self):
        def asset(data):
            packed = zlib.compress(data)
            payload = struct.pack(">I", len(packed)) + packed
            if len(payload) % 2:
                payload += b"\0"
            return struct.pack(">II", 8 + len(payload), len(data)) + payload

        def collision_section(x):
            data = bytearray(0x80)
            struct.pack_into(">4I", data, 0, 0x10, 1, 0x20, 3)
            struct.pack_into(">3H", data, 0x10, 0, 1, 2)
            for j, point in enumerate(((x, 0, 0), (x + 16, 0, 0), (x, 16, 0))):
                struct.pack_into(">fff", data, 0x20 + j * 20, *point)
            return bytes(data)

        sections = [asset(collision_section(x)) for x in (10, 80)]
        header = bytearray(0x380)
        struct.pack_into(">I", header, 0x24, 2)
        struct.pack_into(">I", header, 0x28, 0x300)
        struct.pack_into(">I", header, 0x2c, 2)
        struct.pack_into(">I", header, 0x30, 0x340)
        struct.pack_into(">2I", header, 0x300, 0x310, 0x318)
        struct.pack_into(">2I", header, 0x310, 1, 0x330)
        struct.pack_into(">2I", header, 0x318, 1, 0x332)
        struct.pack_into(">H", header, 0x330, 0)
        struct.pack_into(">H", header, 0x332, 1)
        first1 = len(sections[0])
        entries = ((0, first1, 0), (first1, first1 + len(sections[1]), 0))
        for i, entry in enumerate(entries):
            struct.pack_into(">3I", header, 0x340 + i * 12, *entry)
        city = asset(bytes(header)) + b"".join(sections)

        for layout, expected in ((0, 10.0), (1, 80.0)):
            mesh = wdc_courses.RoadMesh(city, ("Test", layout, False, (0, len(city))))
            triangles = {
                tuple(tuple(point) for point in triangle)
                for cell in mesh.grid.values() for triangle in cell
            }
            self.assertEqual({triangle[0][0] for triangle in triangles}, {expected})

    @unittest.skipUnless(os.environ.get("WDC_ROM"), "requires the WDC USA cartridge")
    def test_donor_collision_layouts_inflate_only_selected_sections(self):
        rom = Path(os.environ["WDC_ROM"]).read_bytes()
        original_unpack = wdc_courses.unpack_asset
        for record in wdc_courses.courses(rom):
            start, end = record[-1]
            header = original_unpack(rom[start:end])
            layout_table = wdc_courses.word(header, 0x28)
            group = wdc_courses.word(header, layout_table + 4 * record[1])
            section_count = wdc_courses.word(header, group)
            calls = 0

            def counted_unpack(data):
                nonlocal calls
                calls += 1
                return original_unpack(data)

            with self.subTest(course=record[0]), patch.object(wdc_courses, "unpack_asset", side_effect=counted_unpack):
                mesh = wdc_courses.RoadMesh(rom, record)
            self.assertEqual(calls, section_count + 1)
            self.assertTrue(mesh.grid)

    @unittest.skipUnless(os.environ.get("WDC_ROM"), "requires the WDC USA cartridge")
    def test_black_forest_road_proportions_and_grid(self):
        rom = Path(os.environ["WDC_ROM"]).read_bytes()
        record = next(c for c in wdc_courses.courses(rom) if c[0] == "Black Forest A")
        path = wdc_courses.course_path(rom, record)
        route = wdc_courses.Route(path, wdc_courses.RoadMesh(rom, record))
        start, end = record[-1]
        header = wdc_courses.unpack_asset(rom[start:end])

        # The checkpoint gate is a separate pair of original XYZ points near
        # the first collision cross-section. Each WDC metre is 100 AL cm.
        gate = struct.unpack_from(">6f", header, wdc_courses.word(header, 0xe0) + 8)
        reference_width = math.dist(gate[:3], gate[3:]) * 100
        road = route.road_stations(452, 600)
        left, right = road[0]
        self.assertAlmostEqual(math.dist(left, right), reference_width, delta=12)
        self.assertAlmostEqual(right[1]-left[1], 100*(gate[2]-gate[5]), delta=1)
        # The planar-axis conversion keeps the driver's left and right intact.
        a, b = path[:2]
        self.assertAlmostEqual(route.points[1][0]-route.points[0][0], -100*(b[0]-a[0]))
        self.assertAlmostEqual(route.points[1][2]-route.points[0][2], 100*(b[1]-a[1]))

        points = [tuple(map(round, p)) for edge in road for p in edge]
        faces = []
        for i in range(452):
            a = 2*i
            c = (a+2) % len(points)
            faces.extend([(a,a+1,c), (a+1,c+1,c)])
        for i in range(16):
            markers = struct.unpack_from(">6f", header, 0x174 + i*24)
            midpoint = [(p+q)/2 for p,q in zip(markers[:3], markers[3:])]
            x,y,z,_,seed,_ = route.grid_position(i,faces,points)
            expected = route.transform(*midpoint)
            self.assertEqual((x,z), (round(expected[0]),round(expected[2])))
            self.assertLess(abs(y-expected[1]), 12)
            self.assertIn(seed, range(904))

    @unittest.skipUnless(os.environ.get("WDC_ROM"), "requires the WDC USA cartridge")
    def test_donor_catalogs_and_reverse_paths(self):
        rom = Path(os.environ["WDC_ROM"]).read_bytes()
        paths = {c[0]: wdc_courses.course_path(rom, c) for c in wdc_courses.courses(rom)}
        self.assertEqual(len(paths), 58)
        for name, points in paths.items():
            if name.endswith("R"):
                self.assertEqual(points, [paths[name[:-1]][0], *reversed(paths[name[:-1]][1:])])
