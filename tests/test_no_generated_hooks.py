"""The USA build changes no ROM body in place.

A change of game behaviour belongs in guest source, with a named call to the host
where it needs one. docs/decompilation.md describes the method.
"""
from pathlib import Path
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]


class NoGeneratedHookTests(unittest.TestCase):
    def test_usa_config_has_no_hook_and_no_instruction_patch(self):
        patches = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))["patches"]
        self.assertEqual(patches.get("hook", []), [])
        self.assertEqual(patches.get("instruction", []), [])


if __name__ == "__main__":
    unittest.main()
