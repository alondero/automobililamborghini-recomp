"""USA instruction witnesses for rain producers; no renderer/parity claim."""
from pathlib import Path
import hashlib
import re
import struct
import unittest

from tests import build_scene_reference as scene_reference

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"
SCENE_SOURCE = (ROOT / "guest/scene_builder.c").read_text(encoding="utf-8")
SCENE_HEADER = (ROOT / "guest/scene_builder.h").read_text(encoding="utf-8")
GLOBALS = (ROOT / "guest/guest_globals.h").read_text(encoding="utf-8")
SCENE_SEAMS = (ROOT / "src/lambo_scene_seams.cpp").read_text(encoding="utf-8")


@unittest.skipUnless(ROM.exists(), "verified USA cartridge required")
class RainHookTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = ROM.read_bytes()
        if hashlib.sha256(cls.rom).hexdigest() != "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c":
            raise AssertionError("USA cartridge identity mismatch")

    def test_spray_uses_resolved_body_at_overlay_completion(self):
        # The scene builder is guest source: the oracle pins the original
        # site, and the source makes the same guarded call.
        site = next(text for pc, text in scene_reference.SEAMS if pc == 0x8000E310)
        self.assertRegex(site, r"0x80098830\s*\)\s*&\s*4\b")
        self.assertRegex(site, r"\b0x800986E8\b")
        self.assertRegex(SCENE_SOURCE, r"if \(object_flags & OBJECT_AT_PARENT\) \{\s*lambo_scene_spray\(\(u16\)row\);")
        self.assertEqual(SCENE_SOURCE.count("lambo_scene_spray("), 1)
        self.assertRegex(SCENE_HEADER, r"#define object_flags\s+scratch\b")
        self.assertRegex(GLOBALS, r"#define scratch\s+S16_AT\(0x80098830u\)")
        self.assertRegex(GLOBALS, r"#define row\s+S16_AT\(0x800986e8u\)")
        self.assertRegex(SCENE_SEAMS, r"lambo_rain_spray\(rdram, static_cast<uint16_t>\(ctx->r4\)\);")
        def word(pc):
            return struct.unpack_from(">I", self.rom, pc - 0x7FFFF400)[0]
        self.assertEqual(word(0x8000BF4C), 0xA42986E8)  # sh t1, parent index
        self.assertEqual(word(0x8000E30C), 0xADAF0004)  # sw t7, DL target

    def test_road_insertions_follow_pointer_stores_and_keep_record_register(self):
        sites = dict(scene_reference.SEAMS)
        for load, store, target, record, command in [
            (0x8000CF24, 0x8000CF28, 11, 10, 14),
            (0x8000D7B8, 0x8000D7BC, 10, 24, 12),
        ]:
            with self.subTest(store=hex(store)):
                def word(pc):
                    return struct.unpack_from(">I", self.rom, pc - 0x7FFFF400)[0]
                self.assertEqual(word(load), (35 << 26) | (record << 21) | (target << 16) | 4)
                self.assertEqual(word(store), (43 << 26) | (command << 21) | (target << 16) | 4)
                self.assertRegex(sites[store + 4], rf"scene_reference_road\(rdram, \(uint32_t\)ctx->r{record}\)")
        # One function draws every segment. Its call sits between the road and
        # wall commands and passes the segment record. The walk uses it for the
        # camera's segment and for each candidate.
        record = r"track_segments\[segment\]"
        self.assertRegex(SCENE_SOURCE, (
            rf"GFX\(RUN_LIST, {record}\.road\);\s*"
            rf"lambo_scene_road\(\(u32\)&{record}\);\s*"
            rf"GFX\(RUN_LIST, {record}\.walls\);"))
        self.assertEqual(SCENE_SOURCE.count("lambo_scene_road("), 1)
        for segment in ("camera_segment", "candidate_segment"):
            self.assertEqual(SCENE_SOURCE.count(f"draw_track_segment({segment});"), 1)
        self.assertRegex(SCENE_SEAMS, r"lambo_rain_road\(rdram, arg\(ctx->r4\)\);")


class RainCacheHookTests(unittest.TestCase):
    def test_track_load_invalidates_cached_geometry(self):
        # Race setup sends one request right after it publishes the new track.
        setup = (ROOT / "guest/race_setup.c").read_text(encoding="utf-8")
        self.assertRegex(setup, (r"track_header = TRACK_DATA;\s*"
                                 r"lambo_race_seam\(RACE_SEAM_TRACK_LOADED\);"))
        seams = (ROOT / "src/lambo_race_seams.cpp").read_text(encoding="utf-8")
        text = seams.split("case RACE_SEAM_TRACK_LOADED:")[1].split("break;")[0]
        self.assertRegex(text, r"\blambo_rain_invalidate\s*\(\s*\)\s*;")
        loaded = re.search(r"\blambo_track_patch_on_track_loaded\b", text)
        invalidate = re.search(r"\blambo_rain_invalidate\b", text)
        self.assertIsNotNone(loaded)
        self.assertIsNotNone(invalidate)
        self.assertLess(loaded.start(), invalidate.start())


if __name__ == "__main__":
    unittest.main()
