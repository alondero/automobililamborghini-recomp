"""Miyoo Mini recompiler inputs: what the stock handheld build keeps and drops."""
import importlib.util
from pathlib import Path
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("gen_miyoo_recomp", ROOT / "scripts/gen_miyoo_recomp.py")
miyoo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(miyoo)


class PlanTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.section, cls.patches = miyoo.load_inputs()
        cls.funcs, cls.hle, cls.stubs, cls.ignored, cls.trapped = miyoo.plan(cls.section, cls.patches)
        cls.names = {name for name, _, _ in cls.funcs}

    def test_every_libultra_route_is_renamed_and_ignored(self):
        self.assertIn("osRecvMesg", self.hle)
        self.assertIn("__osViInit", self.hle)
        for name, routed in self.hle.items():
            self.assertEqual(routed, "hle_" + name)
            self.assertIn(routed, self.ignored)

    def test_native_overrides_get_no_recompiled_body(self):
        for name in miyoo.NATIVE:
            self.assertIn(name, self.ignored)
            self.assertNotIn(name, self.trapped)

    def test_functions_replaced_by_guest_sources_on_desktop_are_recompiled(self):
        for name in miyoo.RETAIL_BODIES:
            self.assertIn(name, self.names)
            self.assertNotIn(name, self.ignored)
            self.assertNotIn(name, self.stubs)

    def test_every_guest_source_replacement_keeps_its_retail_body(self):
        registry = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        replaced = {entry["symbol"] for entry in registry["replacement"]}
        self.assertEqual(set(miyoo.RETAIL_BODIES), replaced - set(miyoo.NATIVE))
        self.assertFalse(replaced & set(self.trapped))

    def test_no_function_is_both_stubbed_and_ignored(self):
        self.assertFalse(set(self.stubs) & set(self.ignored))

    def test_trapped_functions_have_no_runtime_replacement(self):
        replaced = set(miyoo.NATIVE) | set(self.hle.values())
        self.assertFalse(set(self.trapped) & replaced)

    def test_console_os_yield_is_a_handheld_native(self):
        name = "func_8007D95C"
        self.assertIn(name, miyoo.NATIVE)
        self.assertIn(name, self.ignored)
        self.assertNotIn(name, self.trapped)
        self.assertNotIn(name, self.stubs)
        self.assertNotIn(name, self.hle)
        source = (ROOT / "miyoo/hh/hh_lambo.c").read_text(encoding="utf-8")
        self.assertIn(f"void {name}(uint8_t *rdram, recomp_context *ctx)", source)


class HookTests(unittest.TestCase):
    """The only patches carried over from the desktop config."""

    @classmethod
    def setUpClass(cls):
        cls.hooks = tomllib.loads("[patches]\n" + miyoo.HOOKS)["patches"]["hook"]
        section, _ = miyoo.load_inputs()
        cls.spans = {f["name"]: (f["vram"], f["vram"] + f["size"]) for f in section["functions"]}

    def test_hooks_sit_inside_their_functions(self):
        for hook in self.hooks:
            start, end = self.spans[hook["func"]]
            self.assertTrue(start <= hook["before_vram"] < end, hook)

    def test_main_loop_waits_for_an_event(self):
        hook = next(h for h in self.hooks if h["before_vram"] == 0x80001CA4)
        self.assertIn("hh_lambo_main_loop_idle", hook["text"])

    def test_race_load_waits_for_queued_frames(self):
        # State 7 overwrites menu assets that queued display lists still use.
        hook = next(h for h in self.hooks if h["before_vram"] == 0x80001CD0)
        self.assertIn("0x800CE6AC", hook["text"])
        self.assertIn("0x80098270", hook["text"])
        self.assertIn("return", hook["text"])

    def test_no_desktop_only_patches(self):
        self.assertEqual(len(self.hooks), 2)
        self.assertNotIn("patches.instruction", miyoo.HOOKS)


if __name__ == "__main__":
    unittest.main()
