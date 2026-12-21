"""Machine-check the USA scene-builder boundary and replacement wiring."""
import hashlib
from pathlib import Path
import re
import struct
import tomllib
import unittest

from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"
ROM_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"
BODY_SHA256 = "bd94f73e351b3bf85ed892058764d1bd137e0875c2936c2f402c73383373c511"
NAME = "func_8000A6C0"
ENTRY = 0x80009AC0
ROM_OFFSET = 0xA6C0
SIZE = 0x49A8
FRAME = 0x1B0
CALLERS = {
    0x80004F30, 0x800050E4, 0x80005394, 0x800053A8,
    0x800394D0, 0x800394DC, 0x8003C010, 0x8003C01C,
}
CALLEES = {"func_80045BDC": 3, "func_80075278": 5, "func_80075720": 4, "func_80076024": 6}
SEAMS = [
    "lambo_scene_begin", "lambo_scene_end", "lambo_scene_object_begin",
    "lambo_scene_object_end", "lambo_scene_object_distance",
    "lambo_scene_visibility_begin", "lambo_scene_road", "lambo_scene_scenery",
    "lambo_scene_row_entry", "lambo_scene_row_more", "lambo_scene_row_residual",
    "lambo_scene_near_row", "lambo_scene_drawn_slot", "lambo_scene_spray",
]
FIRST_SEAM_ADDRESS = 0x8F000018


class ReplacementWiringTests(unittest.TestCase):
    def test_registry_and_generation_inputs_own_the_complete_body(self):
        definition = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        entry = next(item for item in definition["replacement"] if item["symbol"] == NAME)
        self.assertEqual(entry["status"], "behavioral")
        self.assertEqual(entry["source"], "guest/scene_builder.c")
        self.assertEqual(entry["documentation"], "docs/scene-builder-source.md")
        self.assertTrue((ROOT / entry["source"]).is_file())
        self.assertTrue((ROOT / entry["documentation"]).is_file())
        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        self.assertIn(NAME, config["patches"]["ignored"])
        self.assertNotIn(NAME, config["patches"]["stubs"])
        self.assertFalse([h for h in config["patches"]["hook"] if h.get("func") == NAME])
        self.assertFalse([i for i in config["patches"]["instruction"] if i.get("func") == NAME])

    def test_no_generated_hook_still_targets_the_replaced_range(self):
        # A hook inside the old body under another name would silently vanish.
        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        inside = [h for h in config["patches"]["hook"]
                  if ENTRY <= h.get("before_vram", 0) < ENTRY + SIZE]
        self.assertEqual(inside, [])
        generator = (ROOT / "scripts/gen_syms_toml.py").read_text(encoding="utf-8")
        self.assertNotIn(f'func = "{NAME}"', generator)

    def test_every_seam_has_one_address_declaration_and_registration(self):
        symbols = (ROOT / "guest/symbols.ld").read_text(encoding="utf-8")
        calls = (ROOT / "src/lambo_guest_calls.h").read_text(encoding="utf-8")
        patches = (ROOT / "src/lambo_guest_patches.cpp").read_text(encoding="utf-8")
        header = (ROOT / "guest/scene_builder.h").read_text(encoding="utf-8")
        source = (ROOT / "guest/scene_builder.c").read_text(encoding="utf-8")
        host = (ROOT / "src/lambo_scene_seams.cpp").read_text(encoding="utf-8")
        for index, seam in enumerate(SEAMS):
            address = FIRST_SEAM_ADDRESS + index * 4
            self.assertEqual(len(re.findall(rf"^{seam} = 0x{address:08X};$", symbols, re.M)), 1, seam)
            self.assertIn(f"void {seam}(uint8_t*, recomp_context*);", calls)
            self.assertIn(f"{{0x{address:08x}, {seam}}}", patches)
            self.assertEqual(len(re.findall(rf"\b{seam}\(", header)), 1, seam)
            self.assertIn(f"{seam}(", source)
            self.assertEqual(len(re.findall(rf'extern "C" void {seam}\(', host)), 1, seam)
        addresses = [int(value, 16) for value in re.findall(r"= (0x8F0000[0-9A-F]{2});", symbols)]
        self.assertEqual(len(addresses), len(set(addresses)))

    def test_build_inputs_list_the_source_and_its_tests(self):
        build = (ROOT / "scripts/build_guest_patches.py").read_text(encoding="utf-8")
        self.assertIn('"scene_builder"', build)
        cmake = (ROOT / "cmake/GuestPatches.cmake").read_text(encoding="utf-8")
        self.assertIn("guest/scene_builder.c guest/scene_builder.h", cmake)
        self.assertIn("lambo_scene_builder_parity", cmake)
        self.assertIn("lambo_scene_seams_abi", cmake)
        self.assertIn("src/lambo_scene_seams.cpp", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))
        for script in ("scripts/build_guest_source_smoke.py", "tools/check_guest_source_mods.py"):
            self.assertIn(f'"{NAME}"', (ROOT / script).read_text(encoding="utf-8"))
        fixture = (ROOT / "tests/mods/guest_source/fixture.c").read_text(encoding="utf-8")
        self.assertIn(f'section(".recomp_hook.{NAME}")', fixture)
        self.assertIn(f'section(".recomp_hook_return.{NAME}")', fixture)

    def test_oracle_seam_sites_are_the_retired_hook_sites(self):
        text = (ROOT / "tests/build_scene_reference.py").read_text(encoding="utf-8")
        sites = [int(value, 16) for value in re.findall(r"^    \((0x8000[0-9A-F]{4}), ", text, re.M)]
        self.assertEqual(len(sites), 20)
        self.assertEqual(sites, sorted(sites))
        self.assertTrue(all(ENTRY <= site < ENTRY + SIZE for site in sites))
        self.assertEqual(sites[0], ENTRY)


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class SceneBuilderBoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.rom = ROM.read_bytes()
        cls.evidence = cls.analysis.evidence_for(NAME)

    def test_rom_hash_symbol_range_and_body_digest(self):
        self.assertEqual(hashlib.sha256(self.rom).hexdigest(), ROM_SHA256)
        vram, size = self.analysis.functions[NAME][:2]
        self.assertEqual((vram, size), (ENTRY, SIZE))
        self.assertEqual(hashlib.sha256(self.rom[ROM_OFFSET:ROM_OFFSET + SIZE]).hexdigest(), BODY_SHA256)
        self.assertEqual(struct.unpack_from(">I", self.rom, ROM_OFFSET)[0], 0x27BDFE50)

    def test_single_frame_boundary_has_no_static_escape(self):
        evidence = self.evidence
        self.assertEqual(evidence["vram"], ENTRY)
        self.assertEqual(evidence["size"], SIZE)
        self.assertEqual(evidence["prologue"]["kind"], "frame")
        self.assertEqual(evidence["prologue"]["frame_size"], FRAME)
        self.assertEqual(evidence["terminal_epilogue"]["kind"], "matching_frame")
        self.assertEqual(evidence["terminal_epilogue"]["frame_size"], FRAME)
        self.assertEqual(evidence["outside_static_targets"], [])
        self.assertEqual(evidence["nested_prologues"], [])
        self.assertEqual(len(evidence["return_shapes"]), 1)
        self.assertEqual(evidence["return_shapes"][0]["frame_size"], FRAME)
        self.assertEqual(evidence["jump_table_refs"], [])
        self.assertEqual(evidence["tail_call_like_edges"], [])
        self.assertEqual(evidence["stored_address_refs"], [])
        self.assertEqual(evidence["materialized_pointer_refs"], [])

    def test_static_callers_and_callees_match_the_layout(self):
        evidence = self.evidence
        self.assertEqual(set(evidence["direct_jal_callers"]), CALLERS)
        counts = {}
        for edge in evidence["direct_jal_edges"]:
            counts[edge["target_name"]] = counts.get(edge["target_name"], 0) + 1
        self.assertEqual(counts, CALLEES)

    def test_lens_flare_camera_function_is_a_separate_unit(self):
        other = self.analysis.evidence_for("func_80032450")
        self.assertEqual(other["vram"], 0x80031850)
        self.assertEqual(other["prologue"]["frame_size"], 0x40)
        self.assertEqual(set(other["direct_jal_callers"]), {0x80004AF8, 0x80005250})
        end = ENTRY + SIZE
        self.assertTrue(other["vram"] >= end)
        for edge in other["direct_jal_edges"]:
            self.assertNotEqual(edge["target_name"], NAME)
        self.assertNotIn("func_80032450", CALLEES)

    def test_oracle_and_evidence_agree_on_the_body(self):
        text = (ROOT / "tests/build_scene_reference.py").read_text(encoding="utf-8")
        self.assertIn(f'BODY_SHA256 = "{BODY_SHA256}"', text)
        self.assertIn(f"VRAM = 0x{ENTRY:08X}", text)
        self.assertIn(f"SIZE = 0x{SIZE:X}", text)


if __name__ == "__main__":
    unittest.main()
