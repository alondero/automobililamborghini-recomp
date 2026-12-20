"""USA instruction witnesses for rain producers; no renderer/parity claim."""
from pathlib import Path
import hashlib
import re
import struct
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"


@unittest.skipUnless(ROM.exists(), "verified USA cartridge required")
class RainHookTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = ROM.read_bytes()
        if hashlib.sha256(cls.rom).hexdigest() != "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c":
            raise AssertionError("USA cartridge identity mismatch")

    def test_spray_uses_resolved_body_at_overlay_completion(self):
        hooks = tomllib.loads((ROOT / "lamborghini.us.toml").read_text())["patches"]["hook"]
        hook = next(h for h in hooks if "lambo_rain_spray" in h["text"])
        self.assertEqual(hook["before_vram"], 0x8000E310)
        self.assertRegex(hook["text"], r"0x80098830\s*\)\s*&\s*4\b")
        self.assertRegex(hook["text"], r"\b0x800986E8\b")
        def word(pc):
            return struct.unpack_from(">I", self.rom, pc - 0x7FFFF400)[0]
        self.assertEqual(word(0x8000BF4C), 0xA42986E8)  # sh t1, parent index
        self.assertEqual(word(0x8000E30C), 0xADAF0004)  # sw t7, DL target

    def test_road_insertions_follow_pointer_stores_and_keep_record_register(self):
        hooks = tomllib.loads((ROOT / "lamborghini.us.toml").read_text())["patches"]["hook"]
        for load, store, target, record, command in [
            (0x8000CF24, 0x8000CF28, 11, 10, 14),
            (0x8000D7B8, 0x8000D7BC, 10, 24, 12),
        ]:
            with self.subTest(store=hex(store)):
                def word(pc):
                    return struct.unpack_from(">I", self.rom, pc - 0x7FFFF400)[0]
                self.assertEqual(word(load), (35 << 26) | (record << 21) | (target << 16) | 4)
                self.assertEqual(word(store), (43 << 26) | (command << 21) | (target << 16) | 4)
                hook = next(h for h in hooks if h.get("before_vram") == store + 4)
                self.assertEqual(hook["func"], "func_8000A6C0")
                self.assertRegex(hook["text"], rf"\bctx\s*->\s*r{record}\b")
                self.assertRegex(hook["text"], r"\blambo_rain_road\b")


class RainCacheHookTests(unittest.TestCase):
    def test_track_load_invalidates_cached_geometry(self):
        hooks = tomllib.loads((ROOT / "lamborghini.us.toml").read_text())["patches"]["hook"]
        hook = next(h for h in hooks if h.get("before_vram") == 0x80006094)
        text = hook["text"]
        self.assertRegex(text, r"\blambo_rain_invalidate\s*\(\s*\)\s*;")
        loaded = re.search(r"\blambo_track_patch_on_track_loaded\b", text)
        invalidate = re.search(r"\blambo_rain_invalidate\b", text)
        self.assertIsNotNone(loaded)
        self.assertIsNotNone(invalidate)
        self.assertLess(loaded.start(), invalidate.start())


if __name__ == "__main__":
    unittest.main()
