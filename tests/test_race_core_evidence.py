"""Machine-check the boundaries and wiring of the race-core and menu-screen replacements."""
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct
import tomllib
import unittest

from tests.build_race_core_reference import BODIES
from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"
ROM_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"

# symbol: guest unit, frame size, direct callers, direct calls
UNITS = {
    "func_80032450": ("race_camera", 0x40, [0x80004AF8, 0x80005250], {
        "func_80075720": 19, "func_80066F84": 1, "func_80076338": 4, "func_80075730": 5,
        "func_800758F0": 4, "func_8005A7B0": 4, "func_80037F5C": 6, "func_80014100": 1,
        "func_80014390": 2, "func_80037780": 3}),
    "boot_pad_apply_calibration": ("race_setup", 0x60, [0x80001E6C], {
        "func_80067630": 1, "func_8000637C": 4, "func_80008E08": 2, "func_80068390": 2,
        "func_800674C0": 1, "func_80067658": 1, "func_800676B4": 1, "func_80075C60": 2,
        "func_80011710": 1, "func_80015044": 1, "func_80065710": 1, "func_80075730": 2,
        "func_800758F0": 2, "func_80011F70": 8, "func_80075C30": 2, "func_80013328": 2,
        "func_800670BC": 1, "func_80014390": 1, "func_80066F84": 1}),
    "func_8005AC84": ("wall_collision", 0x38, [0x80016E2C], {
        "func_80037780": 1, "func_8005A7B0": 1, "func_80075720": 13, "func_80066F84": 2,
        "func_80075730": 2, "func_800758F0": 2}),
    "func_8002622C": ("engine_update", 0x30, [
        0x8001926C, 0x800194C4, 0x8001B918, 0x8001C014, 0x8001CA40, 0x8001CC18, 0x8001D3E8,
        0x8001DB94], {
        "func_80066F84": 1, "func_800671F8": 1, "func_80067328": 2, "func_80014100": 1,
        "func_8001EC1C": 1, "func_800170C4": 1, "func_80010ED4": 1, "func_80037BC0": 1,
        "func_80014D50": 1}),
    "func_8002AE94": ("track_triggers", 0x30, [0x80027B5C, 0x80027B88, 0x80028100, 0x8002812C], {
        "func_8002A228": 1, "func_80066F84": 4, "func_8005482C": 4, "func_80075720": 2,
        "func_8006AB20": 2, "func_80075730": 2, "func_800758F0": 2}),
    "func_80011F70": ("object_spawn", 0x38, [
        0x80006A30, 0x80007E78, 0x80007F98, 0x80008058, 0x800080B4, 0x80008110, 0x8000816C,
        0x800081C8, 0x800127A8, 0x8001280C, 0x80012868], {"func_80011ADC": 1}),
    "func_800170C4": ("vehicle_motion", 0x40, [0x80026B0C], {
        "func_80075720": 6, "func_8005AC84": 1, "func_80037780": 1, "func_80014390": 2}),
    "func_80009158": ("pace_control", 8, [0x80002B80], {}),
    "func_80028250": ("route_progress", 0x30, [
        0x80019248, 0x800194BC, 0x8001B910, 0x8001B928, 0x8001CBCC, 0x8001CC28], {
        "func_80066F84": 2, "func_8002AE94": 4, "func_80075720": 5}),
    "func_80038D6C": ("menu_screens", 0x90, [
        0x80001E5C, 0x80001F5C, 0x80002038, 0x80002064, 0x80002140], {
        "func_8004384C": 1, "func_80038110": 1, "func_800454DC": 6, "func_8004C070": 1,
        "func_8004D468": 78, "func_8004FBDC": 1, "func_8003CD84": 1, "func_8004DDE8": 1,
        "func_800486D8": 17, "func_80049024": 20, "func_80042270": 17, "func_80044E2C": 14,
        "func_80049894": 18, "func_8000A6C0": 4, "func_8004CCB4": 31, "func_8005464C": 22,
        "func_8004DB08": 2, "func_80041C14": 4, "func_80041E04": 1}),
}
SEAMS = {
    "lambo_race_seam": 0x8F000070, "lambo_race_camera_distance": 0x8F000074,
    "lambo_race_camera_height": 0x8F000078, "lambo_race_grid_slot": 0x8F00007C,
}
JR_RA = 0x03E00008


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def guest(symbol):
    return read(f"guest/{UNITS[symbol][0]}.c")


class ReplacementWiringTests(unittest.TestCase):
    def test_registry_and_generation_inputs_own_each_complete_body(self):
        registry = {item["symbol"]: item for item in tomllib.loads(read("decompilation.toml"))["replacement"]}
        patches = tomllib.loads(read("lamborghini.us.toml"))["patches"]
        for symbol, (unit, *_) in UNITS.items():
            with self.subTest(symbol=symbol):
                entry = registry[symbol]
                self.assertEqual(entry["status"], "behavioral")
                self.assertEqual(entry["source"], f"guest/{unit}.c")
                self.assertEqual(entry["documentation"], f"docs/{unit.replace('_', '-')}-source.md")
                self.assertEqual(patches["ignored"].count(symbol), 1)
                self.assertNotIn(symbol, patches["stubs"])
                self.assertFalse([h for h in patches["hook"] if h.get("func") == symbol])
                self.assertFalse([i for i in patches["instruction"] if i.get("func") == symbol])

    def test_sources_call_only_the_recorded_services(self):
        for symbol, (unit, _, _, calls) in UNITS.items():
            with self.subTest(symbol=symbol):
                self.assertIn(f'"{unit}"', read("scripts/build_guest_patches.py"))
                called = set(re.findall(r"\b(func_[0-9A-F]{8})\(", guest(symbol))) - {symbol}
                self.assertEqual(called, set(calls))
                self.assertEqual(set(BODIES[symbol]["callees"]), set(calls))

    def test_only_setup_and_cameras_cross_to_the_host(self):
        symbols, calls = read("guest/symbols.ld"), read("src/lambo_guest_calls.h")
        for name, address in SEAMS.items():
            with self.subTest(name=name):
                self.assertRegex(symbols, rf"(?i)\b{name}\s*=\s*0x{address:08X}\b")
                self.assertIn(name, calls)
        for symbol in UNITS.keys() - {"func_80032450", "boot_pad_apply_calibration"}:
            self.assertNotIn("lambo_", guest(symbol))


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class BoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.evidence = {symbol: cls.analysis.evidence_for(symbol) for symbol in UNITS}
        cls.rom = ROM.read_bytes()

    def test_rom_hash_ranges_and_body_digests(self):
        self.assertEqual(hashlib.sha256(self.rom).hexdigest(), ROM_SHA256)
        for symbol, body in BODIES.items():
            with self.subTest(symbol=symbol):
                self.assertEqual(tuple(self.analysis.functions[symbol][:2]), (body["vram"], body["size"]))
                offset = body["vram"] - 0x80000000 + 0xC00
                data = self.rom[offset:offset + body["size"]]
                self.assertEqual(hashlib.sha256(data).hexdigest(), body["sha256"])

    def test_each_range_ends_with_its_return_and_delay_slot(self):
        # Two declared sizes used to drop the delay slot that pops the frame.
        for symbol, body in BODIES.items():
            with self.subTest(symbol=symbol):
                offset = body["vram"] - 0x80000000 + 0xC00
                words = struct.unpack_from(f">{body['size'] // 4}I", self.rom, offset)
                pop = 0x27BD0000 | UNITS[symbol][1]
                end = max(i for i, word in enumerate(words) if word == JR_RA)
                self.assertLess(end + 1, len(words))
                self.assertIn(pop, (words[end - 1], words[end + 1]))
                self.assertFalse(any(words[end + 2:]), "only zero padding may follow the delay slot")

    def test_single_frame_boundaries_have_no_static_escape(self):
        for symbol, (_, frame, _, _) in UNITS.items():
            evidence = self.evidence[symbol]
            self.assertEqual(evidence["prologue"]["frame_size"], frame, symbol)
            self.assertEqual(evidence["terminal_epilogue"]["kind"], "matching_frame", symbol)
            self.assertEqual([r["frame_size"] for r in evidence["return_shapes"]], [frame], symbol)
            for key in ("outside_static_targets", "nested_prologues", "jump_table_refs",
                        "tail_call_like_edges", "stored_address_refs", "materialized_pointer_refs"):
                with self.subTest(symbol=symbol, key=key):
                    self.assertEqual(evidence[key], [])

    def test_static_callers_and_callees(self):
        for symbol, (_, _, callers, calls) in UNITS.items():
            with self.subTest(symbol=symbol):
                evidence = self.evidence[symbol]
                self.assertEqual(list(evidence["direct_jal_callers"]), callers)
                self.assertEqual(Counter(e["target_name"] for e in evidence["direct_jal_edges"]), calls)

    def test_documented_constants_match_the_rom(self):
        # Sources read constants from their original addresses. The comment is
        # documentation, rounded to the digits it shows.
        checked = 0
        for symbol in UNITS:
            for name, kind, address, value in re.findall(
                    r"#define (\w+) (F32|F64)_AT\((0x8008[0-9a-f]{4})u\)\s*/\* (-?[0-9.]+)", guest(symbol)):
                actual = struct.unpack_from(">f" if kind == "F32" else ">d", self.rom,
                                            int(address, 16) - 0x80000000 + 0xC00)[0]
                digits = len(value.partition(".")[2])
                with self.subTest(symbol=symbol, name=name):
                    self.assertAlmostEqual(actual, float(value), delta=0.5001 * 10 ** -digits)
                checked += 1
        self.assertGreater(checked, 40)


if __name__ == "__main__":
    unittest.main()
