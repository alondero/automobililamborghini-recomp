import unittest
from pathlib import Path
import tomllib

from scripts.gen_mod_patch_guards import protected_addresses


class PatchGuardTests(unittest.TestCase):
    def test_preserves_patched_functions_but_allows_stock_hooks(self):
        config = {"patches": {
            "stubs": ["stub"],
            "hook": [{"func": "injected"}, {"func": "injected"}],
            "instruction": [{"func": "changed"}],
        }}
        symbols = {"section": [{"functions": [
            {"name": "stock", "vram": 0x80000400},
            {"name": "injected", "vram": 0x80001000},
            {"name": "changed", "vram": 0x80002000},
            {"name": "stub", "vram": 0x80003000},
        ]}]}
        self.assertEqual(protected_addresses(config, symbols),
                         [0x80001000, 0x80002000, 0x80003000])

    def test_unknown_patch_target_fails_generation(self):
        with self.assertRaisesRegex(ValueError, "missing"):
            protected_addresses({"patches": {"stubs": ["missing"]}},
                                {"section": []})

    def test_mods_can_hook_every_function_the_port_changed(self):
        # Guest source can be regenerated, so a replaced body stays hookable.
        root = Path(__file__).resolve().parents[1]
        config = tomllib.loads((root / "lamborghini.us.toml").read_text(encoding="utf-8"))
        symbols = tomllib.loads((root / "lamborghini.syms.toml").read_text(encoding="utf-8"))
        registry = tomllib.loads((root / "decompilation.toml").read_text(encoding="utf-8"))
        layout = {f["name"]: f["vram"] for section in symbols["section"] for f in section["functions"]}
        protected = set(protected_addresses(config, symbols))
        self.assertEqual(protected, {layout[name] for name in config["patches"]["stubs"]})
        self.assertFalse(protected & {layout[entry["symbol"]] for entry in registry["replacement"]})


if __name__ == "__main__":
    unittest.main()
