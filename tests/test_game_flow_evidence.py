"""Machine-check the USA race frame state machine boundary and replacement wiring."""
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct
import sys
import tomllib
import unittest

from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
import build_flow_reference  # noqa: E402

ROM = ROOT / "Automobili Lamborghini (USA).z64"
ROM_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"
BODY_SHA256 = "8e7a775cc2f875aac1e80c7117f0093e5b66f5b02c835b0f55ba7b8885120eb0"
SYMBOL = "func_800030F8"
ENTRY = 0x800024F8
ROM_OFFSET = 0x30F8
SIZE = 0x2F20
FRAME = 0xE8
CALL_EDGES = {
    "func_80008E90": 5, "func_80008ECC": 7, "func_80009158": 1, "func_8000A6C0": 4,
    "func_8000F068": 4, "func_800102D8": 2, "func_800152BC": 1, "func_800165FC": 2,
    "func_80019D20": 2, "func_800256C0": 1, "func_8002807C": 1, "func_80031960": 1,
    "func_80032450": 2, "func_80036854": 1, "func_80050860": 1, "func_800657CC": 1,
    "func_80066F84": 2, "func_800671F8": 2, "func_80067328": 1, "func_800673A0": 1,
    "func_80067428": 1, "func_800676B4": 5, "func_8006A8B4": 3, "func_80071148": 1,
    "func_80075500": 5, "func_80075720": 1, "func_80075730": 1, "func_800758F0": 1,
}
# (table address, `jr` address, targets)
JUMP_TABLES = (
    (0x8008D6B0, 0x8000320C, (0x80003214, 0x80003284, 0x800032BC, 0x8000323C, 0x80003268,
                             0x80003850, 0x80003814)),
    (0x8008D6CC, 0x80004168, (0x80004170, 0x80004170, 0x800041BC, 0x80004338, 0x80004338)),
    (0x8008D6E8, 0x80004B24, (0x80004B2C, 0x80004B2C, 0x80004B68, 0x80004D58, 0x80004D58)),
)
DISPATCHER = "func_800028D0"
DISPATCH_TABLE = 0x8008D610
SEAM_NAMES = ("TASK_BEGIN", "SPLIT_WIDE_BEGIN", "SKY_BEGIN", "SKY_END", "CAMERA_OVERLAY",
              "PANEL_BEGIN", "PANEL_END", "RACE_RESTART")
FOLLOW_ON = "func_8003CD84"


def text(path):
    return (ROOT / path).read_text(encoding="utf-8")


def rom_offset(address):
    return address - 0x80000400 + 0x1000


class ReplacementWiringTests(unittest.TestCase):
    def test_registry_and_generation_inputs_own_the_complete_body(self):
        definition = tomllib.loads(text("decompilation.toml"))
        entry = next(item for item in definition["replacement"] if item["symbol"] == SYMBOL)
        self.assertEqual(entry["status"], "behavioral")
        self.assertEqual(entry["source"], "guest/game_flow.c")
        self.assertEqual(entry["documentation"], "docs/game-flow-source.md")
        self.assertTrue((ROOT / entry["source"]).is_file())
        self.assertTrue((ROOT / entry["documentation"]).is_file())
        config = tomllib.loads(text("lamborghini.us.toml"))
        self.assertIn(SYMBOL, config["patches"]["ignored"])
        self.assertNotIn(SYMBOL, config["patches"]["stubs"])
        self.assertFalse([h for h in config["patches"]["hook"] if h.get("func") == SYMBOL])
        self.assertFalse([i for i in config["patches"]["instruction"]
                          if i.get("func") == SYMBOL])

    def test_generation_inputs_carry_no_race_frame_hook(self):
        self.assertNotIn(f'func = "{SYMBOL}"', text("scripts/gen_syms_toml.py"))
        self.assertNotRegex(text("scripts/race_field_patches.py"), rf"hook\(\s*'{SYMBOL}'")

    def test_host_interception_stays_ahead_of_the_dispatch_table(self):
        # Warp, reset, save state and replay run in the top-level dispatcher
        # before it reads the state word, never inside the replaced body.
        config = tomllib.loads(text("lamborghini.us.toml"))
        owners = {}
        for hook in config["patches"]["hook"]:
            for name in ("lambo_reset_tick", "lambo_warp_tick", "lambo_savestate_tick", "lambo_replay_dispatch_begin",
                         "lambo_replay_dispatch_end"):
                if f"{name}(rdram" in hook["text"]:
                    owners[name] = (hook["func"], hook["before_vram"])
        self.assertEqual(owners, {
            "lambo_reset_tick": (DISPATCHER, 0x80001CD0),
            "lambo_warp_tick": (DISPATCHER, 0x80001CD0),
            "lambo_savestate_tick": (DISPATCHER, 0x80001CD4),
            "lambo_replay_dispatch_begin": (DISPATCHER, 0x80001CD8),
            "lambo_replay_dispatch_end": (DISPATCHER, 0x800024E8)})

    def test_guest_build_and_manual_calls_are_registered(self):
        self.assertIn('"game_flow"', text("scripts/build_guest_patches.py"))
        symbols, patches = text("guest/symbols.ld"), text("src/lambo_guest_patches.cpp")
        calls = text("src/lambo_guest_calls.h")
        for name, address in (("lambo_flow_seam", 0x8F000058), ("lambo_flow_fov", 0x8F00005C),
                              ("lambo_flow_sky_visible", 0x8F000060)):
            self.assertIn(f"{name} = 0x{address:08X};", symbols)
            self.assertIn(f"{{0x{address:08x}, {name}}}", patches)
            self.assertIn(f"void {name}(uint8_t*, recomp_context*);", calls)
        for name in (SYMBOL, *CALL_EDGES):
            self.assertIn(f"void {name}(uint8_t*, recomp_context*);", calls)
        cmake = text("cmake/GuestPatches.cmake")
        for dependency in ("guest/game_flow.c", "guest/game_flow.h", "guest/flow_seam.h"):
            self.assertIn(dependency, cmake)

    def test_guest_calls_every_original_service_and_no_other(self):
        source, header = text("guest/game_flow.c"), text("guest/game_flow.h")
        called = set(re.findall(r"\b(func_[0-9A-F]{8})\(", source)) - {SYMBOL}
        self.assertEqual(called, set(CALL_EDGES))
        declared = set(re.findall(r"^\w+ (func_[0-9A-F]{8})\(", header, re.M))
        self.assertEqual(declared, set(CALL_EDGES))
        self.assertEqual(set(re.findall(r"\b(lambo_\w+)\(", source)),
                         {"lambo_flow_seam", "lambo_flow_fov", "lambo_flow_sky_visible"})

    def test_seam_requests_agree_across_guest_host_and_oracle(self):
        enum = dict((name, int(value)) for name, value in re.findall(
            r"FLOW_SEAM_(\w+) = (\d+)", text("guest/flow_seam.h")))
        count = enum.pop("COUNT")
        self.assertEqual(enum, {name: index for index, name in enumerate(SEAM_NAMES)})
        self.assertEqual(count, len(SEAM_NAMES))
        self.assertEqual(build_flow_reference.SEAMS, enum)
        host = text("src/lambo_game_flow.cpp")
        sent = set(re.findall(r"FLOW_SEAM_(\w+)", text("guest/game_flow.c")))
        for name in SEAM_NAMES:
            self.assertIn(f"case FLOW_SEAM_{name}:", host)
        self.assertEqual(sent, set(SEAM_NAMES))
        self.assertEqual({name for _, name in build_flow_reference.SEAM_HOOKS}, sent)

    def test_frozen_hook_inventory(self):
        addresses = [address for address, _ in build_flow_reference.SEAM_HOOKS]
        addresses += build_flow_reference.FOV_HOOKS + [build_flow_reference.SKY_HOOK]
        self.assertEqual(len(addresses), 18)
        self.assertEqual(len(set(addresses)), 18)
        for address in addresses:
            self.assertTrue(ENTRY <= address < ENTRY + SIZE and address % 4 == 0)
        self.assertEqual(build_flow_reference.CALLEES, set(CALL_EDGES))


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class GameFlowBoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.rom = ROM.read_bytes()
        cls.evidence = cls.analysis.evidence_for(SYMBOL)

    def words(self, address, count):
        return struct.unpack_from(f">{count}I", self.rom, rom_offset(address))

    def test_rom_hash_symbol_range_and_body_digest(self):
        self.assertEqual(hashlib.sha256(self.rom).hexdigest(), ROM_SHA256)
        self.assertEqual(self.analysis.functions[SYMBOL][:2], (ENTRY, SIZE))
        body = self.rom[ROM_OFFSET:ROM_OFFSET + SIZE]
        self.assertEqual(hashlib.sha256(body).hexdigest(), BODY_SHA256)
        self.assertEqual((build_flow_reference.VRAM, build_flow_reference.ROM_OFFSET,
                          build_flow_reference.SIZE, build_flow_reference.BODY_SHA256),
                         (ENTRY, ROM_OFFSET, SIZE, BODY_SHA256))

    def test_single_frame_boundary_has_no_static_escape(self):
        evidence = self.evidence
        self.assertEqual(evidence["prologue"], {
            "kind": "frame", "frame_size": FRAME, "first_instruction": 0x27BDFF18})
        self.assertEqual(evidence["terminal_epilogue"], {
            "kind": "matching_frame", "address": 0x80005410, "frame_size": FRAME})
        self.assertEqual(evidence["return_shapes"], [{"address": 0x80005410, "frame_size": FRAME}])
        self.assertFalse(evidence["fallthrough"]["entry_can_fall_through"])
        self.assertFalse(evidence["fallthrough"]["exit_can_fall_through"])
        for key in ("outside_static_targets", "incoming_static_branches", "nested_prologues",
                    "jump_table_refs", "tail_call_like_edges", "stored_address_refs",
                    "materialized_pointer_refs", "containing_symbols", "overlapping_symbols"):
            self.assertEqual(evidence[key], [], key)

    def test_branch_structure(self):
        edges = self.evidence["static_branch_edges"]
        self.assertEqual(len(edges), 212)
        self.assertTrue(all(edge["inside"] for edge in edges))
        self.assertEqual(len({edge["target"] for edge in edges}), 143)

    def test_saved_registers_and_stack_use(self):
        # Prologue: ra at 0x2C, s1/s0 at 0x28/0x24 of the 0xE8 frame.
        self.assertEqual(self.words(ENTRY, 4), (0x27BDFF18, 0xAFBF002C, 0xAFB10028, 0xAFB00024))
        deepest = 0
        for word in self.words(ENTRY, SIZE // 4):
            opcode, base, immediate = word >> 26, (word >> 21) & 31, word & 0xFFFF
            if opcode in (0x2B, 0x39) and base == 29 and immediate < 0x24:
                deepest = max(deepest, immediate)
        self.assertEqual(deepest, 0x18)

    def test_static_caller_and_ordered_callees_match_the_layout(self):
        self.assertEqual(self.evidence["direct_jal_callers"], [0x80001E80])
        edges = Counter(edge["target_name"] for edge in self.evidence["direct_jal_edges"])
        self.assertEqual(dict(edges), CALL_EDGES)
        self.assertEqual(sum(edges.values()), 60)
        body = self.words(ENTRY, SIZE // 4)
        self.assertFalse([w for w in body if w >> 26 == 0 and w & 0x3F == 9], "indirect call")

    def test_register_jumps_are_the_three_jump_tables_and_the_return(self):
        body = self.words(ENTRY, SIZE // 4)
        jumps = [ENTRY + index * 4 for index, word in enumerate(body) if word & 0xFC1FFFFF == 8]
        self.assertEqual(jumps, [jump for _, jump, _ in JUMP_TABLES] + [0x80005410])
        for table, _, targets in JUMP_TABLES:
            self.assertEqual(self.words(table, len(targets)), targets)
            self.assertTrue(all(ENTRY <= target < ENTRY + SIZE for target in targets))

    def test_other_in_range_data_words_are_isolated_asset_bytes(self):
        owned = {rom_offset(table) + index * 4 for table, _, targets in JUMP_TABLES
                 for index in range(len(targets))}
        self.assertEqual(self.evidence["range_pointer_refs"]["materialized"], [])
        stored = self.evidence["range_pointer_refs"]["stored"]
        self.assertTrue(owned <= {reference["rom_offset"] for reference in stored})
        others = [r for r in stored if r["rom_offset"] not in owned]
        self.assertEqual(len(others), 17)
        for reference in others:
            self.assertFalse(reference["table_like"])
            self.assertEqual(reference["table_run_length"], 1)
            self.assertGreater(reference["rom_offset"], 0x87690)

    def test_state_seven_prepares_the_race_then_falls_into_state_eight(self):
        # Table entry N-1 serves state N. State 7 calls the loader, stores 8 to
        # the state word and continues into the only call of this body.
        table = self.words(DISPATCH_TABLE, 16)
        self.assertEqual(table[6:8], (0x80001E6C, 0x80001E80))
        block = self.words(table[6], 6)
        loader = self.analysis.functions["boot_pad_apply_calibration"][0]
        self.assertEqual(block[0], 0x0C000000 | (loader & 0x0FFFFFFF) >> 2)
        stores = [w for w in block[1:5] if w >> 26 == 0x29]
        self.assertEqual(len(stores), 1)
        self.assertEqual(stores[0] & 0xFFFF, 0xE6AC)
        self.assertEqual(block[5], 0x0C000000 | (ENTRY & 0x0FFFFFFF) >> 2)
        self.assertFalse([w for w in block[1:5] if w >> 26 in (1, 2, 3, 4, 5, 6, 7)])

    def test_oracle_relocation_count(self):
        from scripts import race_field_patches as fields
        refs = fields.references(self.rom, [(SYMBOL, ENTRY, SIZE)])
        self.assertEqual(len(refs), build_flow_reference.RELOCATIONS)
        self.assertEqual(len(refs), 52)

    def test_follow_on_menu_setup_boundary_assessment(self):
        # Assessment only; docs/game-flow-source.md records why it is deferred.
        evidence = self.analysis.evidence_for(FOLLOW_ON)
        entry, size = self.analysis.functions[FOLLOW_ON][:2]
        self.assertEqual((entry, size), (0x8003C184, 0x18FC))
        self.assertEqual(evidence["prologue"]["frame_size"], 0x60)
        self.assertEqual(evidence["return_shapes"], [{"address": 0x8003DA78, "frame_size": 0x60}])
        for key in ("outside_static_targets", "incoming_static_branches", "nested_prologues",
                    "tail_call_like_edges", "stored_address_refs", "materialized_pointer_refs",
                    "containing_symbols"):
            self.assertEqual(evidence[key], [], key)
        self.assertEqual(len(evidence["static_branch_edges"]), 98)
        self.assertEqual(evidence["direct_jal_callers"], [
            0x80038018, 0x800380A4, 0x800380F0, 0x8003813C, 0x80038764, 0x800424A0, 0x8004D1C4])
        self.assertEqual(dict(Counter(e["target_name"] for e in evidence["direct_jal_edges"])),
                         {"func_80011710": 1, "func_80013328": 2, "func_80054BCC": 1})
        table = self.words(0x8008E268, 31)
        self.assertTrue(all(entry <= target < entry + size for target in table))
        # The overlapping carve is an interior address that nothing calls.
        self.assertEqual(evidence["overlapping_symbols"], ["func_8003DD40"])
        interior = self.analysis.functions["func_8003DD40"]
        self.assertEqual(interior[0] + interior[1], entry + size)
        self.assertEqual(self.analysis.evidence_for("func_8003DD40")["direct_jal_callers"], [])


if __name__ == "__main__":
    unittest.main()
