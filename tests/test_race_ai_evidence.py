"""Machine-check the USA race/AI body boundary and replacement wiring."""
import hashlib
from pathlib import Path
import struct
import tomllib
import unittest

from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"
ROM_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"
BODY_SHA256 = "19ac91a9c8736901a6a6e6623da8ce2019ef2f2c20b01886d1166c99db8a1594"
ENTRY = 0x8002C77C
SIZE = 0x45DC
CALLEES = {
    "func_80029DCC", "func_8002A070", "func_80037F5C", "func_80066F84",
    "func_80075720", "func_80075730", "func_800758F0",
}


class ReplacementWiringTests(unittest.TestCase):
    def test_registry_and_generation_inputs_own_the_complete_body(self):
        definition = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        entry = next(item for item in definition["replacement"]
                     if item["symbol"] == "func_8002D37C")
        self.assertEqual(entry["status"], "behavioral")
        self.assertEqual(entry["source"], "guest/race_ai.c")
        self.assertEqual(entry["documentation"], "docs/race-ai-source.md")
        self.assertTrue((ROOT / entry["source"]).is_file())
        self.assertTrue((ROOT / entry["documentation"]).is_file())
        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        self.assertIn("func_8002D37C", config["patches"]["ignored"])
        self.assertNotIn("func_8002D37C", config["patches"]["stubs"])
        self.assertFalse([h for h in config["patches"]["hook"]
                          if h.get("func") == "func_8002D37C"])
        self.assertFalse([i for i in config["patches"]["instruction"]
                          if i.get("func") == "func_8002D37C"])

    def test_guest_source_patch_registers_cap_query_and_service_declaration(self):
        calls = (ROOT / "src/lambo_guest_calls.h").read_text(encoding="utf-8")
        self.assertIn("void func_80037F5C(uint8_t*, recomp_context*);", calls)
        self.assertIn("void lambo_ai_maneuver_cap_query(uint8_t*, recomp_context*);", calls)
        patches = (ROOT / "src/lambo_guest_patches.cpp").read_text(encoding="utf-8")
        self.assertIn("{0x8f000014, lambo_ai_maneuver_cap_query}", patches)
        build = (ROOT / "scripts/build_guest_patches.py").read_text(encoding="utf-8")
        self.assertIn('"race_ai"', build)


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class RaceAiBoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.rom = ROM.read_bytes()

    def test_rom_hash_symbol_range_and_body_digest(self):
        self.assertEqual(hashlib.sha256(self.rom).hexdigest(), ROM_SHA256)
        vram, size = self.analysis.functions["func_8002D37C"][:2]
        self.assertEqual((vram, size), (ENTRY, 0x45DC))
        self.assertEqual(hashlib.sha256(self.rom[0x2D37C:0x2D37C + 0x45DC]).hexdigest(),
                         BODY_SHA256)
        self.assertEqual(struct.unpack_from(">I", self.rom, 0x2D37C)[0], 0x27BDFFB8)

    def test_single_frame_boundary_has_no_static_escape(self):
        evidence = self.analysis.evidence_for("func_8002D37C")
        self.assertEqual(evidence["vram"], ENTRY)
        self.assertEqual(evidence["size"], SIZE)
        self.assertEqual(evidence["prologue"]["kind"], "frame")
        self.assertEqual(evidence["prologue"]["frame_size"], 0x48)
        self.assertEqual(evidence["terminal_epilogue"]["kind"], "matching_frame")
        self.assertEqual(evidence["terminal_epilogue"]["frame_size"], 0x48)
        self.assertEqual(evidence["outside_static_targets"], [])
        self.assertEqual(evidence["nested_prologues"], [])
        self.assertEqual(len(evidence["return_shapes"]), 1)
        self.assertEqual(evidence["return_shapes"][0]["frame_size"], 0x48)
        self.assertEqual(evidence["jump_table_refs"], [])
        self.assertEqual(evidence["tail_call_like_edges"], [])
        self.assertEqual(evidence["stored_address_refs"], [])
        self.assertEqual(evidence["materialized_pointer_refs"], [])

    def test_static_callers_and_ordered_callees_match_the_layout(self):
        evidence = self.analysis.evidence_for("func_8002D37C")
        self.assertEqual(set(evidence["direct_jal_callers"]), {
            0x80019264, 0x800194B4, 0x8001CA38, 0x8001CC10, 0x8001DB8C})
        self.assertEqual({edge["target_name"] for edge in evidence["direct_jal_edges"]},
                         CALLEES)
        self.assertEqual(len(evidence["direct_jal_edges"]), 24)


if __name__ == "__main__":
    unittest.main()
