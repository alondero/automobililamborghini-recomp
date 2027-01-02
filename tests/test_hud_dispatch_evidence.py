"""Machine-check the USA 2D dispatcher boundary and replacement wiring."""
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct
import sys
import tomllib
import unittest

from tests.guest_names import guest_source, service_names
from tools.boundary_analysis import BoundaryAnalysis

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
import build_hud_reference  # noqa: E402

ROM = ROOT / "Automobili Lamborghini (USA).z64"
ROM_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"
BODY_SHA256 = "c4ddc32132a2b4c3b72ddb47d399db86fc96b6afe5eaec38a076e81877a699a5"
SYMBOL = "func_80050860"
ENTRY = 0x8004FC60
ROM_OFFSET = 0x50860
SIZE = 0x3DEC
FRAME = 0x140
CALL_EDGES = {
    "func_8004C070": 15, "func_8004CCB4": 12, "func_8004D468": 51, "func_8004DB08": 15,
    "func_8005464C": 14, "func_80054FFC": 6, "func_80056318": 3, "func_800583B8": 5,
    "func_80058464": 5, "func_80058530": 6, "func_80058614": 2, "func_80058770": 2,
    "func_80058C48": 5, "func_80059564": 1, "func_80059C2C": 4, "func_80066F84": 5,
    "func_800717E0": 5,
}
ANCHOR_NAMES = (
    "SPLIT_WIDE_END", "PIN_LEFT", "PIN_RIGHT", "PIN_RESET", "MINIMAP_PIN", "MINIMAP_PIN_2P",
    "MINIMAP_RESET", "QUAD_TEXT_BEGIN", "QUAD_LEFT", "QUAD_RIGHT", "QUAD_QUARTER_LEFT",
    "QUAD_QUARTER_RIGHT", "QUAD_NONE", "QUAD_PANEL_PIN", "QUAD_PANEL_RESET", "QUAD_TEXT_END",
)


def text(path):
    return (ROOT / path).read_text(encoding="utf-8")


class ReplacementWiringTests(unittest.TestCase):
    def test_registry_and_generation_inputs_own_the_complete_body(self):
        definition = tomllib.loads(text("decompilation.toml"))
        entry = next(item for item in definition["replacement"] if item["symbol"] == SYMBOL)
        self.assertEqual(entry["status"], "behavioral")
        self.assertEqual(entry["source"], "guest/hud_dispatch.c")
        self.assertEqual(entry["documentation"], "docs/hud-dispatch-source.md")
        self.assertTrue((ROOT / entry["source"]).is_file())
        self.assertTrue((ROOT / entry["documentation"]).is_file())
        config = tomllib.loads(text("lamborghini.us.toml"))
        self.assertIn(SYMBOL, config["patches"]["ignored"])
        self.assertNotIn(SYMBOL, config["patches"]["stubs"])
        self.assertFalse([h for h in config["patches"].get("hook", []) if h.get("func") == SYMBOL])
        self.assertFalse([i for i in config["patches"].get("instruction", [])
                          if i.get("func") == SYMBOL])

    def test_generation_inputs_carry_no_dispatcher_hook(self):
        generator = text("scripts/gen_syms_toml.py")
        self.assertNotIn(f'func = "{SYMBOL}"', generator)
        fields = text("scripts/race_field_patches.py")
        self.assertNotRegex(fields, rf"hook\(\s*'{SYMBOL}'")
        self.assertNotRegex(fields, rf"\('{SYMBOL}',")

    def test_no_hook_moves_hud_geometry(self):
        # The frame builder's brackets are guest calls in guest/game_flow.c. A
        # hook in func_8004384C once claimed to move the minimap outline; that
        # body draws the menu background, so it moved the flag after a race.
        config = tomllib.loads(text("lamborghini.us.toml"))
        self.assertEqual([(hook["func"], hook["before_vram"]) for hook in config["patches"].get("hook", [])
                          if "lambo_ws_" in hook["text"]], [])

    def test_guest_build_and_manual_calls_are_registered(self):
        symbols = text("guest/symbols.ld")
        self.assertIn("lambo_hud_anchor = 0x8F000050;", symbols)
        self.assertIn("lambo_hud_blue_bar_removed = 0x8F000054;", symbols)
        patches = text("src/lambo_guest_patches.cpp")
        self.assertIn("{0x8f000050, lambo_hud_anchor}", patches)
        self.assertIn("{0x8f000054, lambo_hud_blue_bar_removed}", patches)
        calls = text("src/lambo_guest_calls.h")
        for name in (SYMBOL, "lambo_hud_anchor", "lambo_hud_blue_bar_removed", *CALL_EDGES):
            self.assertIn(f"void {name}(uint8_t*, recomp_context*);", calls)

    def test_guest_calls_every_original_service_and_no_other(self):
        source = guest_source("guest/hud_dispatch.c")
        header = guest_source("guest/hud_dispatch.h")
        called = set(re.findall(r"\b(func_[0-9A-F]{8})\(", source)) - {SYMBOL}
        self.assertEqual(called, set(CALL_EDGES))
        declared = set(re.findall(r"^void (func_[0-9A-F]{8})\(", header, re.M)) | set(service_names().values()) & called
        self.assertEqual(declared, set(CALL_EDGES))
        self.assertEqual(set(re.findall(r"\b(lambo_\w+)\(", source)),
                         {"lambo_hud_anchor", "lambo_hud_blue_bar_removed", "lambo_hud_style", "lambo_quick_restart",
                          "lambo_watch"})
        # The one port-owned emitter, which asks its own setting before it draws.
        self.assertEqual(source.count("draw_tire_display();"), 1)
        self.assertIn("!lambo_get_tire_display()) return;", text("guest/tire_display.c"))

    def test_anchor_requests_agree_across_guest_host_and_oracle(self):
        enum = dict((name, int(value)) for name, value in re.findall(
            r"HUD_ANCHOR_(\w+) = (\d+)", text("guest/hud_anchor.h")))
        count = enum.pop("COUNT")
        self.assertEqual(enum, {name: index for index, name in enumerate(ANCHOR_NAMES)})
        self.assertEqual(count, len(ANCHOR_NAMES))
        self.assertEqual(build_hud_reference.ANCHORS, enum)
        host = text("src/lambo_hud.cpp")
        for name in ANCHOR_NAMES:
            self.assertRegex(host, rf"case HUD_ANCHOR_{name}: lambo_ws_{name.lower()}\(rdram\); break;")
        # Every request the frozen hooks made is one the guest source sends.
        sent = set(re.findall(r"HUD_ANCHOR_(\w+)", text("guest/hud_dispatch.c")))
        self.assertEqual({name for _, name in build_hud_reference.ANCHOR_HOOKS}, sent)
        self.assertEqual(sent, set(ANCHOR_NAMES))

    def test_frozen_hook_inventory(self):
        self.assertEqual(len(build_hud_reference.ANCHOR_HOOKS), 69)
        addresses = [address for address, _ in build_hud_reference.ANCHOR_HOOKS]
        addresses += build_hud_reference.BLUE_STRIP_HOOKS
        addresses += [address for address, _ in build_hud_reference.PLACE_TEXT_HOOKS]
        addresses += build_hud_reference.PLACE_NUMBER_HOOKS
        addresses += build_hud_reference.PLACE_SUFFIX_HOOKS
        self.assertEqual(len(addresses), 77)
        self.assertEqual(len(set(addresses)), 77)
        for address in addresses:
            self.assertTrue(ENTRY <= address < ENTRY + SIZE and address % 4 == 0)
        self.assertEqual(build_hud_reference.CALLEES, set(CALL_EDGES))


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class HudDispatchBoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)
        cls.rom = ROM.read_bytes()
        cls.evidence = cls.analysis.evidence_for(SYMBOL)

    def test_rom_hash_symbol_range_and_body_digest(self):
        self.assertEqual(hashlib.sha256(self.rom).hexdigest(), ROM_SHA256)
        self.assertEqual(self.analysis.functions[SYMBOL][:2], (ENTRY, SIZE))
        body = self.rom[ROM_OFFSET:ROM_OFFSET + SIZE]
        self.assertEqual(hashlib.sha256(body).hexdigest(), BODY_SHA256)
        self.assertEqual(struct.unpack_from(">I", body)[0], 0x27BDFEC0)
        self.assertEqual((build_hud_reference.VRAM, build_hud_reference.ROM_OFFSET,
                          build_hud_reference.SIZE), (ENTRY, ROM_OFFSET, SIZE))

    def test_single_frame_boundary_has_no_static_escape(self):
        evidence = self.evidence
        self.assertEqual(evidence["prologue"], {
            "kind": "frame", "frame_size": FRAME, "first_instruction": 0x27BDFEC0})
        self.assertEqual(evidence["terminal_epilogue"], {
            "kind": "matching_frame", "address": 0x80053A44, "frame_size": FRAME})
        self.assertEqual(evidence["return_shapes"], [{"address": 0x80053A44, "frame_size": FRAME}])
        self.assertFalse(evidence["fallthrough"]["entry_can_fall_through"])
        self.assertFalse(evidence["fallthrough"]["exit_can_fall_through"])
        for key in ("outside_static_targets", "incoming_static_branches", "nested_prologues",
                    "jump_table_refs", "tail_call_like_edges", "stored_address_refs",
                    "materialized_pointer_refs", "containing_symbols", "overlapping_symbols"):
            self.assertEqual(evidence[key], [], key)

    def test_branch_structure(self):
        edges = self.evidence["static_branch_edges"]
        self.assertEqual(len(edges), 181)
        self.assertTrue(all(edge["inside"] for edge in edges))
        self.assertEqual(len({edge["target"] for edge in edges}), 148)

    def test_saved_registers_and_stack_use(self):
        # Prologue: ra at 0x34, s2/s1/s0 at 0x30/0x2C/0x28 of the 0x140 frame.
        words = struct.unpack_from(">5I", self.rom, ROM_OFFSET)
        self.assertEqual(words, (0x27BDFEC0, 0xAFBF0034, 0xAFB20030, 0xAFB1002C, 0xAFB00028))
        # Outgoing stack arguments never pass 0x18(sp): the deepest call
        # (func_80056318) takes seven words.
        deepest = 0
        for offset in range(0, SIZE, 4):
            word, = struct.unpack_from(">I", self.rom, ROM_OFFSET + offset)
            opcode, base, immediate = word >> 26, (word >> 21) & 31, word & 0xFFFF
            if opcode in (0x2B, 0x39) and base == 29 and immediate < 0x28:
                deepest = max(deepest, immediate)
        self.assertEqual(deepest, 0x18)

    def test_static_caller_and_ordered_callees_match_the_layout(self):
        self.assertEqual(self.evidence["direct_jal_callers"], [0x800053F4])
        vram, size = self.analysis.functions["func_800030F8"][:2]
        self.assertTrue(vram <= 0x800053F4 < vram + size)
        edges = Counter(edge["target_name"] for edge in self.evidence["direct_jal_edges"])
        self.assertEqual(dict(edges), CALL_EDGES)
        self.assertEqual(sum(edges.values()), 156)

    def test_in_range_data_words_are_isolated_asset_bytes(self):
        # Eight ROM words outside the code segment happen to hold a value in
        # the body's range. None is aligned to a table or sits in code.
        stored = self.evidence["range_pointer_refs"]["stored"]
        self.assertEqual(self.evidence["range_pointer_refs"]["materialized"], [])
        self.assertEqual(len(stored), 8)
        for reference in stored:
            self.assertFalse(reference["table_like"])
            self.assertEqual(reference["table_run_length"], 1)
            self.assertGreater(reference["rom_offset"], 0x87690)

    def test_oracle_relocation_count(self):
        from scripts import race_field_patches as fields
        refs = fields.references(self.rom, [(SYMBOL, ENTRY, SIZE)])
        self.assertEqual(len(refs), build_hud_reference.RELOCATIONS)
        self.assertEqual(len(refs), 103)


if __name__ == "__main__":
    unittest.main()
