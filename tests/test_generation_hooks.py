"""Regeneration must preserve every checked-in gameplay/platform hook."""
import ast
from pathlib import Path
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]


class GenerationHooksTests(unittest.TestCase):
    def test_generator_matches_checked_in_patches(self):
        # Parse without executing the ROM-dependent generator.
        tree = ast.parse((ROOT / "scripts/gen_syms_toml.py").read_text(encoding="utf-8"))
        blocks = next(
            ast.literal_eval(node.value)
            for node in tree.body
            if isinstance(node, ast.Assign)
            and any(isinstance(target, ast.Name) and target.id == "PATCH_BLOCKS"
                    for target in node.targets)
        )
        base = tomllib.loads(blocks)["patches"]
        checked = tomllib.loads(
            (ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))["patches"]
        # The generator emits PATCH_BLOCKS verbatim, then appends the
        # ROM-derived race-field tables; the base hooks/instructions must stay
        # the exact prefix of the checked-in arrays.
        for kind, entries in base.items():
            with self.subTest(kind=kind):
                self.assertGreaterEqual(len(checked[kind]), len(entries))
                self.assertEqual(checked[kind][:len(entries)], entries)


if __name__ == "__main__":
    unittest.main()
