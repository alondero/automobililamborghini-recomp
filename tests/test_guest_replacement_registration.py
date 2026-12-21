"""Every guest-source replacement keeps its USA entry in the base function table.

The ROM generator omits replaced functions. The port adds their entries back so
runtime mods can find, hook and conflict with them, and indirect calls resolve.
"""
from pathlib import Path
import re
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]


class GuestReplacementRegistrationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        registry = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        cls.replaced = [entry["symbol"] for entry in registry["replacement"]]
        symbols = tomllib.loads((ROOT / "lamborghini.syms.toml").read_text(encoding="utf-8"))
        cls.layout = {f["name"]: (f["vram"], f["size"])
                      for section in symbols["section"] for f in section["functions"]}
        source = (ROOT / "src/register_overlays.cpp").read_text(encoding="utf-8")
        block = source[source.index("const FuncEntry replacements[] = {"):]
        block = block[:block.index("};")]
        cls.registered = {name: (int(vram, 16), int(size, 16)) for name, vram, size in
                          re.findall(r"\{(\w+), (0x[0-9a-fA-F]+)u, (0x[0-9a-fA-F]+)\}", block)}

    def test_base_table_lists_each_replacement_at_its_entry_and_size(self):
        self.assertEqual(set(self.registered), set(self.replaced))
        for name in self.replaced:
            with self.subTest(name=name):
                self.assertEqual(self.registered[name], self.layout[name])

    def test_every_service_called_by_guest_source_has_a_base_entry(self):
        # When a mod hooks a replacement, the runtime regenerates the compiled
        # guest body and resolves its calls through the base table. A missing
        # entry fails the whole mod load with an internal error.
        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        ignored = set(config["patches"]["ignored"])
        source = (ROOT / "src/register_overlays.cpp").read_text(encoding="utf-8")
        block = source[source.index("const FuncEntry native_overrides[] = {"):]
        block = block[:block.index("};")]
        native = {name: (int(vram, 16), int(size, 0)) for name, vram, size in
                  re.findall(r"\{(\w+), (0x[0-9a-fA-F]+)u, (\w+)\}", block)}
        for name, (vram, size) in native.items():
            with self.subTest(native=name):
                self.assertIn(name, ignored)
                self.assertEqual(vram, self.layout[name][0])
                self.assertEqual(size, 0, "a native body cannot be regenerated from the ROM")
        called = set()
        for path in (ROOT / "guest").glob("*.c"):
            called |= set(re.findall(r"\b(func_[0-9A-F]{8})\(", path.read_text(encoding="utf-8")))
        self.assertIn("func_8006A8B4", called)
        available = (set(self.layout) - ignored) | set(self.registered) | set(native)
        self.assertEqual(called - available, set())

    def test_each_replacement_is_declared_for_the_registration_unit(self):
        calls = (ROOT / "src/lambo_guest_calls.h").read_text(encoding="utf-8")
        for name in self.replaced:
            with self.subTest(name=name):
                self.assertIn(f"void {name}(uint8_t*, recomp_context*);", calls)

    def test_mod_fixtures_cover_each_replacement(self):
        fixture = (ROOT / "tests/mods/guest_source/fixture.c").read_text(encoding="utf-8")
        for script in ("scripts/build_guest_source_smoke.py", "tools/check_guest_source_mods.py"):
            text = (ROOT / script).read_text(encoding="utf-8")
            for name in self.replaced:
                if name == "func_8006B470":
                    continue  # The pit handler predates the fixture and has its own tests.
                with self.subTest(script=script, name=name):
                    self.assertIn(f'"{name}"', text)
        for name in self.replaced:
            if name == "func_8006B470":
                continue
            with self.subTest(name=name):
                self.assertRegex(fixture, rf"recomp_hook(\.|_return\.){name}\b|HOOK\({name},")


if __name__ == "__main__":
    unittest.main()
