"""Check the measured boundaries and wiring of the units in recovered_bodies.json.

The file records, for each recovered function, its range, digest, frame, callers
and calls. With the ROM present every value is measured again. Together with the
older units, these bodies must own every declared function of the program.
"""
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import struct
import tomllib
import unittest

from tests.guest_names import guest_source
from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"
RECOVERED = json.loads((ROOT / "tests/recovered_bodies.json").read_text(encoding="utf-8"))

# Calls of the original that the source leaves out: a loop in contact_search.c whose
# condition is constantly false, and the compiler's 64-bit multiply and divide helpers.
OMITTED_CALLS = {
    "guest/contact_search.c": {"func_80064150", "func_80064EEC"},
    "guest/os/startup.c": {"func_8007DDE8", "func_8007DEE8"},
}


def toml(name):
    return tomllib.loads((ROOT / name).read_text(encoding="utf-8"))


class RecoveredWiringTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.registry = toml("decompilation.toml")
        cls.patches = toml("lamborghini.us.toml")["patches"]
        cls.linked = {entry["symbol"]: entry for entry in cls.registry["replacement"]}
        cls.reference = {entry["symbol"]: entry for entry in cls.registry["reference"]}

    def test_registry_and_generation_inputs_match_the_evidence(self):
        for symbol, row in RECOVERED.items():
            with self.subTest(symbol=symbol):
                is_reference = row.get("reference", False)
                entry = (self.reference if is_reference else self.linked)[symbol]
                self.assertEqual(entry["unit"], row["unit"].replace("_", "-"))
                folder = "guest/os/" if is_reference else "guest/"
                self.assertEqual(str(Path(entry["source"]).parent.as_posix()) + "/", folder)
                self.assertEqual(entry["status"] == "matching", entry["source"].endswith(".s"))
                if not is_reference:
                    self.assertEqual(self.patches["ignored"].count(symbol), 1)
                    self.assertNotIn(symbol, self.patches["stubs"])
        self.assertEqual({s for s, row in RECOVERED.items() if row.get("reference")}, set(self.reference))

    def test_sources_name_their_page_and_call_only_the_recorded_services(self):
        files = {}
        for symbol, row in RECOVERED.items():
            entry = (self.reference if row.get("reference") else self.linked)[symbol]
            files.setdefault((entry["source"], entry["documentation"]), []).append(symbol)
        for (source, page), symbols in files.items():
            with self.subTest(source=source):
                text = guest_source(source)
                self.assertIn(page, text)
                if source.endswith(".s"):
                    continue
                code = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.DOTALL)
                called = set(re.findall(r"\b(func_[0-9A-F]{8})\(", code)) - set(symbols)
                recorded = {name for symbol in symbols for name in RECOVERED[symbol]["calls"]
                            if name.startswith("func_")} - set(symbols)
                self.assertEqual(recorded - called, OMITTED_CALLS.get(source, set()))
                self.assertEqual(called - recorded, set())


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class RecoveredBoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.rom = ROM.read_bytes()

    def words(self, row):
        return struct.unpack_from(f">{row['size'] // 4}I", self.rom, row["vram"] - 0x80000000 + 0xC00)

    def test_ranges_digests_callers_and_calls(self):
        for symbol, row in RECOVERED.items():
            with self.subTest(symbol=symbol):
                self.assertEqual(self.analysis.functions[symbol][:2], (row["vram"], row["size"]))
                offset = row["vram"] - 0x80000000 + 0xC00
                self.assertEqual(hashlib.sha256(self.rom[offset:offset + row["size"]]).hexdigest(), row["sha256"])
                evidence = self.analysis.evidence_for(symbol)
                self.assertEqual(evidence["prologue"]["frame_size"], row["frame"])
                self.assertEqual(list(evidence["direct_jal_callers"]), row["callers"])
                self.assertEqual(Counter(e["target_name"] for e in evidence["direct_jal_edges"]), row["calls"])
                self.assertEqual([ref["rom_offset"] for ref in evidence["stored_address_refs"]], row.get("stored", []))
                self.assertEqual(evidence["materialized_pointer_refs"], row.get("built", []))

    def test_every_branch_and_jump_table_stays_inside_its_body(self):
        for symbol, row in RECOVERED.items():
            low, high = row["vram"], row["vram"] + row["size"]
            with self.subTest(symbol=symbol):
                self.assertEqual(self.analysis.evidence_for(symbol)["outside_static_targets"], row.get("leaves", []))
                for table, entries in row.get("tables", []):
                    for target in struct.unpack_from(f">{entries}I", self.rom, table - 0x80000000 + 0xC00):
                        self.assertTrue(low <= target < high)

    def test_the_recovered_bodies_own_every_declared_function(self):
        registry = toml("decompilation.toml")
        owned = {name for table in ("replacement", "reference") for entry in registry[table]
                 for name in (entry["symbol"], *entry.get("absorbs", []))}
        self.assertEqual(set(self.analysis.functions) - owned, set())

    def test_only_zero_padding_is_left_outside_the_recovered_bodies(self):
        section = toml("lamborghini.syms.toml")["section"][0]
        covered = bytearray(section["size"])
        for vram, size, *_ in self.analysis.functions.values():
            start = vram - section["vram"]
            covered[start:start + size] = b"\1" * size
        code = self.rom[section["rom"]:section["rom"] + section["size"]]
        left = {hex(section["vram"] + at) for at in range(section["size"]) if not covered[at] and code[at]}
        self.assertEqual(left, set())

    def test_documented_constants_match_the_rom(self):
        # The comment beside an address is documentation, rounded to the digits it shows.
        checked = 0
        for path in sorted({entry["source"] for entry in toml("decompilation.toml")["replacement"]}):
            for name, kind, address, value in re.findall(
                    r"#define (\w+) (F32|F64)_AT\((0x8008[0-9a-f]{4})u\)\s*/\* (-?[0-9.]+)",
                    (ROOT / path).read_text(encoding="utf-8")):
                actual = struct.unpack_from(">f" if kind == "F32" else ">d", self.rom,
                                            int(address, 16) - 0x80000000 + 0xC00)[0]
                digits = len(value.partition(".")[2])
                with self.subTest(source=path, name=name):
                    self.assertAlmostEqual(actual, float(value), delta=0.5001 * 10 ** -digits)
                checked += 1
        self.assertGreater(checked, 40)


class HookableSourceTests(unittest.TestCase):
    def test_replacements_are_never_inlined(self):
        """A mod's hook misses the calls that the compiler copies into a caller."""
        sources = {entry["source"] for entry in toml("decompilation.toml")["replacement"]
                   if entry["symbol"] in RECOVERED}
        marked = 0
        for source in sorted(sources):
            for attributes in re.findall(r'__attribute__\(\((.*?)section\("\.recomp_patch"\)',
                                         (ROOT / source).read_text(encoding="utf-8")):
                marked += 1
                self.assertRegex(attributes, r"noinline|naked", source)
        self.assertGreater(marked, 40)


class HostCallTests(unittest.TestCase):
    def test_runtime_table_lists_every_host_call_of_the_guest_source(self):
        """Regenerating a hooked function looks its host calls up in this table."""
        linker = (ROOT / "guest/symbols.ld").read_text(encoding="utf-8")
        table = (ROOT / "src/lambo_guest_patches.cpp").read_text(encoding="utf-8")
        declared = {(name, int(address, 16)) for name, address
                    in re.findall(r"^(\w+) = (0x8F[0-9A-F]+);", linker, re.MULTILINE)}
        registered = {(name, int(address, 16)) for address, name
                      in re.findall(r"\{(0x8f[0-9a-f]+), (\w+)\}", table)}
        self.assertEqual(declared, registered)


if __name__ == "__main__":
    unittest.main()
