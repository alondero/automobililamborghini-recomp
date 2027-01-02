"""Machine-check the USA vehicle physics body boundary and replacement wiring."""
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct
import tomllib
import unittest

from tests.guest_names import guest_source
from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"
ROM_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"
BODY_SHA256 = "2c0a9c713bd5092b68fe29bfad6274f3b1f3fe80aa6e37b4345187ba84d7eb64"
NAME = "func_8001EC1C"
ENTRY = 0x8001E01C
OFFSET = 0x1EC1C
SIZE = 0x6AA4
CALLS = {
    "func_80075720": 18, "func_80037780": 6, "func_80066F84": 3, "func_800139DC": 3,
    "func_80075730": 2, "func_800758F0": 2, "func_80025834": 1,
}


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


class ReplacementWiringTests(unittest.TestCase):
    def test_registry_and_generation_inputs_own_the_complete_body(self):
        entry = next(item for item in tomllib.loads(read("decompilation.toml"))["replacement"]
                     if item["symbol"] == NAME)
        self.assertEqual(entry["status"], "behavioral")
        self.assertEqual(entry["source"], "guest/vehicle_physics.c")
        self.assertEqual(entry["documentation"], "docs/vehicle-physics-source.md")
        patches = tomllib.loads(read("lamborghini.us.toml"))["patches"]
        self.assertIn(NAME, patches["ignored"])
        self.assertNotIn(NAME, patches["stubs"])
        # The 174 table relocations were the body's only generated hooks.
        self.assertFalse([h for h in patches.get("hook", []) if h.get("func") == NAME])
        self.assertFalse([i for i in patches.get("instruction", []) if i.get("func") == NAME])

    def test_guest_build_compiles_the_source_with_only_the_recorded_host_calls(self):
        source = guest_source("guest/vehicle_physics.c")
        called = set(re.findall(r"\b(func_[0-9A-F]{8})\(", source)) - {NAME}
        self.assertEqual(called, set(CALLS))
        self.assertEqual(set(re.findall(r"\blambo_\w+", source)), {"lambo_physics_wheel", "lambo_rival_option"})


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class VehiclePhysicsBoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.evidence = cls.analysis.evidence_for(NAME)
        cls.rom = ROM.read_bytes()

    def test_rom_hash_symbol_range_and_body_digest(self):
        self.assertEqual(hashlib.sha256(self.rom).hexdigest(), ROM_SHA256)
        self.assertEqual(tuple(self.analysis.functions[NAME][:2]), (ENTRY, SIZE))
        self.assertEqual(hashlib.sha256(self.rom[OFFSET:OFFSET + SIZE]).hexdigest(), BODY_SHA256)

    def test_single_frame_boundary_has_no_static_escape(self):
        evidence = self.evidence
        self.assertEqual(evidence["prologue"]["kind"], "frame")
        self.assertEqual(evidence["prologue"]["frame_size"], 0x38)
        self.assertEqual(evidence["terminal_epilogue"]["kind"], "matching_frame")
        self.assertEqual(evidence["terminal_epilogue"]["frame_size"], 0x38)
        self.assertEqual([r["frame_size"] for r in evidence["return_shapes"]], [0x38])
        for key in ("outside_static_targets", "nested_prologues", "jump_table_refs",
                    "tail_call_like_edges", "stored_address_refs", "materialized_pointer_refs"):
            with self.subTest(key=key):
                self.assertEqual(evidence[key], [])

    def test_static_caller_and_callees(self):
        self.assertEqual(list(self.evidence["direct_jal_callers"]), [0x80026B00])
        self.assertEqual(Counter(edge["target_name"] for edge in self.evidence["direct_jal_edges"]),
                         CALLS)

    def test_documented_constants_match_the_rom(self):
        # The guest reads each constant from its original address. The value in
        # the comment is documentation, so keep it true.
        rows = re.findall(r"#define (\w+) (F32|F64)_AT\((0x8008[0-9a-f]{4})u\)\s*/\* (-?[0-9.]+)",
                          read("guest/vehicle_physics.h"))
        self.assertGreater(len(rows), 50)
        for name, kind, address, value in rows:
            with self.subTest(name=name):
                form = ">f" if kind == "F32" else ">d"
                actual = struct.unpack_from(form, self.rom, int(address, 16) - 0x80000000 + 0xC00)[0]
                expected = struct.unpack(form, struct.pack(form, float(value)))[0]
                self.assertEqual(actual, expected)


if __name__ == "__main__":
    unittest.main()
