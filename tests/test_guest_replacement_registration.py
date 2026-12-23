"""Every guest-source replacement keeps its USA entry in the base function table.

The ROM generator omits replaced functions. The port adds their entries back so
runtime mods can find, hook and conflict with them, and indirect calls resolve.
"""
from pathlib import Path
import re
import tomllib
import unittest

from scripts import guest_replacements
from tests.guest_names import guest_source

ROOT = Path(__file__).resolve().parents[1]


class GuestReplacementRegistrationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        registry = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        cls.replaced = [entry["symbol"] for entry in registry["replacement"]]
        symbols = tomllib.loads((ROOT / "lamborghini.syms.toml").read_text(encoding="utf-8"))
        cls.layout = {f["name"]: (f["vram"], f["size"])
                      for section in symbols["section"] for f in section["functions"]}
        cls.entries = guest_replacements.table_entries(cls.replaced, symbols)
        cls.registered = {name: (vram, size) for name, vram, size in cls.entries}

    def test_generated_table_declares_and_lists_each_replacement(self):
        text = guest_replacements.render(self.entries)
        for name in self.replaced:
            vram, size = self.layout[name]
            with self.subTest(name=name):
                self.assertIn(f"void {name}(uint8_t*, recomp_context*);", text)
                self.assertIn(f"{{{name}, 0x{vram:08x}u, 0x{size:x}}},", text)

    def test_replacement_without_a_symbol_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "func_80000001"):
            guest_replacements.table_entries(["func_80000001"], {"section": []})

    def test_registration_uses_the_generated_table(self):
        source = (ROOT / "src/register_overlays.cpp").read_text(encoding="utf-8")
        self.assertIn('#include "lambo_guest_replacements.inc"', source)
        self.assertIn(": guest_replacements) add_entry(", source)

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
            called |= set(re.findall(r"\b(func_[0-9A-F]{8})\(", guest_source(path)))
        self.assertIn("func_8006A8B4", called)
        available = (set(self.layout) - ignored) | set(self.registered) | set(native)
        self.assertEqual(called - available, set())

    def test_mod_fixture_hooks_each_replacement(self):
        fixture = (ROOT / "tests/mods/guest_source/fixture.c").read_text(encoding="utf-8")
        for name in guest_replacements.mod_fixture_symbols():
            with self.subTest(name=name):
                self.assertRegex(fixture, rf"recomp_hook(\.|_return\.){name}\b|HOOK\({name},")


if __name__ == "__main__":
    unittest.main()
