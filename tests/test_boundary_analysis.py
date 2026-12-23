"""ROM-backed boundary evidence used to correct split function declarations."""
from pathlib import Path
import struct
import tempfile
import tomllib
import unittest

from tools.boundary_analysis import (
    BoundaryAnalysis,
    branch_target,
    encode_addiu,
    encode_branch,
    encode_jal,
    encode_jr_ra,
    encode_lui,
    encode_ori,
)

ROOT = Path(__file__).resolve().parents[1]
ROM = ROOT / "Automobili Lamborghini (USA).z64"


# Proven non-independent interior declarations. The key is the owner name in the final
# runtime symbol table; the tuple is (SPLIT_MERGES input head, real size, absorbed tails).
# osSpTaskLoad is renamed from func_8007F41C after the merge pass, so its input key differs.
# Evidence for every entry is recomputed from the ROM below; the list itself is the inventory
# correction being pinned, not proof by assertion.
PROVEN_SPLIT_MERGES = {
    "func_8001EC1C": ("func_8001EC1C", 0x6AA4, ("func_80024C34", "func_8002562C")),
    "func_8002D37C": ("func_8002D37C", 0x45DC, ("func_80030D98", "func_80031850")),
    "func_8000A6C0": ("func_8000A6C0", 0x49A8, ("func_8000E468",)),
    "func_8000F068": ("func_8000F068", 0x1270, ("func_8000F6D8",)),
    "func_800102D8": ("func_800102D8", 0xBFC, ("func_80010B10",)),
    "func_80050860": ("func_80050860", 0x3DEC, ("func_80053A4C", "func_80053C2C", "func_80053FCC", "func_800543FC")),
    "func_80068390": ("func_80068390", 0x1380, ("func_80068B10", "func_8006927C", "func_80069344", "func_800694D4", "func_8006962C")),
    "func_8006DA84": ("func_8006DA84", 0x7E8, ("func_8006DD68", "func_8006E064")),
    "func_80071A10": ("func_80071A10", 0x14E8, ("func_800722F8", "func_80072E34")),
    "func_80072EF8": ("func_80072EF8", 0xB3C, ("func_800731D0", "func_80073240", "func_80073390", "func_80073670", "func_80073750", "func_80073780", "func_800737D0", "func_80073870")),
    "func_80076910": ("func_80076910", 0x7C, ("func_80076950",)),
    "func_8007867C": ("func_8007867C", 0x624, ("func_80078810", "func_80078868", "func_800788B8", "func_800788E8", "func_800789C0", "func_80078A00", "func_80078A40", "func_80078A80", "func_80078AC0", "func_80078AF0", "func_80078B20", "func_80078B30", "func_80078C90")),
    "func_80078CA0": ("func_80078CA0", 0x104, ("func_80078CC0", "func_80078CE4", "func_80078D1C", "func_80078D50")),
    "func_800791B8": ("func_800791B8", 0x120, ("func_80079270",)),
    "func_8007A530": ("func_8007A530", 0x1A0, ("func_8007A5F0",)),
    "func_8007E570": ("func_8007E570", 0xE0, ("func_8007E580", "func_8007E600", "func_8007E640")),
    "func_8007E650": ("func_8007E650", 0x224, ("func_8007E680", "func_8007E6D0", "func_8007E700", "func_8007E81C")),
    "func_8007E880": ("func_8007E880", 0x490, ("func_8007E9AC", "func_8007E9F0", "func_8007EAA0", "func_8007EAC0", "func_8007EB10", "func_8007EB54", "func_8007EB80", "func_8007EC30")),
    "func_8007EE98": ("func_8007EE98", 0x1CC, ("func_8007EEA0", "func_8007EFF0", "func_8007F020")),
    "osSpTaskLoad": ("func_8007F41C", 0x190, ("func_8007F440", "func_8007F528")),
    "func_8007FAA0": ("func_8007FAA0", 0x150, ("func_8007FB30", "func_8007FB80")),
    "func_8008286C": ("func_8008286C", 0x548, ("func_80082AEC", "func_80082C84")),
    "func_80083BDC": ("func_80083BDC", 0x320, ("func_80083DC4",)),
    "func_80084300": ("func_80084300", 0x6C4, ("func_800844E4", "func_80084660")),
}

# These owners were previously sized through a second, independently called function that
# starts immediately after their own matching epilogue. The correction is deliberately a
# shrink plus fragment absorption, not a blanket merge of the nested helper.
EPILOGUE_SPLIT_CORRECTIONS = {
    "func_80060DE4": {
        "size": 0x1A70,
        "helper": "func_80062854",
        "tails": ("func_80061C54", "func_80061F04", "func_80062034", "func_800620FC", "func_8006229C", "func_800626C8"),
    },
    "func_800657CC": {
        "size": 0x1444,
        "helper": "func_80066C10",
        "tails": ("func_800662B4", "func_80066384", "func_800664BC", "func_800665F8", "func_80066728", "func_800667A0", "func_80066828", "func_800668C0", "func_80066A30", "func_80066A58", "func_80066AB4", "func_80066B20", "func_80066B70"),
    },
}

# Further Stage 0 corrections. `shape` records the owner entry form: `frame` has the
# frame adjustment as its first instruction, `leaf` has no frame, and `delayed_frame`
# sign-extends or converts arguments before allocating its frame. `straddling` tails
# are bogus declarations that start inside the owner but continue into separately
# registered independent functions; the independent starts remain declared.
ADDITIONAL_SPLIT_CORRECTIONS = {
    "func_80040868": {"head": "func_80040868", "size": 0xC50, "tails": ("func_80041014", "func_80041204"), "shape": "leaf", "straddling": (), "unstub": True},
    "func_8005F12C": {"head": "func_8005F12C", "size": 0x3F8, "tails": ("func_8005F348", "func_8005F39C", "func_8005F42C"), "shape": "frame", "straddling": (), "unstub": True},
    "func_80074AB8": {"head": "func_80074AB8", "size": 0x88, "tails": ("func_80074B20", "func_80074B30"), "shape": "frame", "straddling": (), "unstub": True},
    "func_8006FC68": {"head": "func_8006FC68", "size": 0x11E0, "tails": ("func_80070548",), "shape": "delayed_frame", "straddling": (), "unstub": False},
    "func_80077030": {"head": "func_80077030", "size": 0xF4, "tails": ("func_80077034", "func_8007707C", "func_800770F0"), "shape": "leaf", "straddling": (), "unstub": False},
    "osAiSetFrequency": {"head": "func_80079730", "size": 0x160, "tails": ("func_80079768", "func_80079838"), "shape": "delayed_frame", "straddling": ("func_80079838",), "unstub": False},
    "func_8007F830": {"head": "func_8007F830", "size": 0x100, "tails": ("func_8007F8C0",), "shape": "leaf", "straddling": (), "unstub": False},
    "func_8007F930": {"head": "func_8007F930", "size": 0x88, "tails": ("func_8007F960",), "shape": "leaf", "straddling": (), "unstub": False},
    "func_80086540": {"head": "func_80086540", "size": 0x310, "tails": ("func_80086724",), "shape": "leaf", "straddling": ("func_80086724",), "unstub": False},
    "func_8007F5F0": {"head": "func_8007F5F0", "size": 0xA8, "tails": ("func_8007F670",), "shape": "frame", "straddling": (), "unstub": True},
    # func_80085290 is the complete SI/Pak manager frame ending immediately before the
    # independently entered func_80085934 helper. It remains race-stubbed because this is
    # MMIO runtime code; the correction is inventory-only, not an un-stub.
    "func_80085290": {"head": "func_80085290", "size": 0x6A4, "tails": ("func_80085370", "func_800853D0", "func_80085420", "func_80085470", "func_800854C0", "func_80085510", "func_8008559C", "func_80085714", "func_80085788", "func_80085910", "func_80085920", "func_80085930"), "shape": "delayed_frame", "straddling": ("func_80085910", "func_80085930"), "unstub": False},
    # The controller-pak layer is three independent frame functions, not one 0x608-byte
    # blob. The two missing dump entries have their own prologues and direct jal callers;
    # they are registered as emitted EXTRA_FUNCS rather than absorbed.
    "func_8007CC50": {"head": "func_8007CC50", "size": 0x2E0, "tails": ("func_8007CC74", "func_8007CD5C", "func_8007CE5C", "func_8007CEA4", "func_8007CEB4"), "shape": "frame", "straddling": ("func_8007CD5C", "func_8007CEB4"), "unstub": False},
    "func_8007CF30": {"head": "func_8007CF30", "size": 0x238, "tails": ("func_8007D040", "func_8007D0C0", "func_8007D120"), "shape": "frame", "straddling": ("func_8007D120",), "unstub": True, "extra": True},
    "func_8007D168": {"head": "func_8007D168", "size": 0xF0, "tails": ("func_8007D1E8",), "shape": "frame", "straddling": (), "unstub": True, "extra": True},
}


def load_generator():
    import importlib.util

    path = ROOT / "scripts" / "gen_syms_toml.py"
    spec = importlib.util.spec_from_file_location("gen_syms_toml", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def historical_declarations():
    """Runtime ranges the split tails had before correction, rebuilt from dump+race inputs."""
    generator = load_generator()
    overrides = generator.parse_race_sizes(generator.RACE_TOML)
    return {
        name: (vram - generator.SPLAT_SHIFT, overrides.get(name, size))
        for name, vram, size in generator.parse_dump(generator.DUMP)
    }


class InstructionEncodingTests(unittest.TestCase):
    def test_relative_jump_and_cop1_targets_are_decoded(self):
        at = 0x80010000
        self.assertEqual(branch_target(encode_branch(4, 3), at), at + 4 + 12)
        self.assertEqual(branch_target(encode_branch(21, -4), at), at + 4 - 16)
        self.assertEqual(branch_target(encode_branch(17, 2, rs=8), at), at + 4 + 8)
        self.assertIsNone(branch_target(encode_jal(0x80012340), at))
        self.assertIsNone(branch_target(encode_jr_ra(), at))

    def test_test_encodings_round_trip(self):
        self.assertEqual(encode_lui(8, 0x8007), 0x3C088007)
        self.assertEqual(encode_addiu(8, 8, -0x1234), 0x2508EDCC)
        self.assertEqual(encode_ori(8, 8, 0x1234), 0x35081234)
        self.assertEqual(encode_jal(0x80012340) >> 26, 3)


class FallthroughShapeTests(unittest.TestCase):
    BASE = 0x80001000
    TARGET = BASE + 0x20

    def analysis_for(self, instructions):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        rom = bytearray(0x40)
        for offset, instruction in instructions.items():
            struct.pack_into(">I", rom, offset, instruction)
        (root / "fixture.z64").write_bytes(rom)
        (root / "symbols.toml").write_text(
            "[[section]]\n"
            'name = ".text"\n'
            "rom = 0\n"
            "vram = 0x80001000\n"
            "size = 0x40\n"
            "functions = []\n",
            encoding="utf-8",
        )
        return BoundaryAnalysis(root / "symbols.toml", root / "fixture.z64")

    def entry_shape(self, instructions):
        return self.analysis_for(instructions).fallthrough_shape(self.TARGET, 4)

    def test_normal_fallthrough_is_not_blocked(self):
        shape = self.entry_shape({
            0x18: 0,
            0x1C: 0,
            0x20: 0,
        })
        self.assertFalse(shape["entry_is_delay_slot"])
        self.assertFalse(shape["entry_blocked_by_unconditional_control"])
        self.assertTrue(shape["entry_can_fall_through"])

    def test_instruction_after_unconditional_branch_is_its_delay_slot(self):
        shape = self.entry_shape({
            0x18: 0,
            0x1C: encode_branch(4, 1),
            0x20: 0,
        })
        self.assertTrue(shape["entry_is_delay_slot"])
        self.assertFalse(shape["entry_blocked_by_unconditional_control"])
        self.assertTrue(shape["entry_can_fall_through"])

    def test_instruction_after_branch_delay_slot_does_not_fall_through(self):
        shape = self.entry_shape({
            0x18: encode_branch(4, 1),
            0x1C: 0,
            0x20: 0,
        })
        self.assertFalse(shape["entry_is_delay_slot"])
        self.assertTrue(shape["entry_blocked_by_unconditional_control"])
        self.assertFalse(shape["entry_can_fall_through"])


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
class BoundaryEvidenceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.analysis = BoundaryAnalysis(ROOT / "lamborghini.syms.toml", ROM)

    def evidence(self, name):
        return self.analysis.evidence_for(name)

    def test_high_value_hud_owner_has_a_matching_frame_and_no_static_escape(self):
        evidence = self.evidence("func_80050860")
        self.assertEqual(evidence["vram"], 0x8004FC60)
        self.assertEqual(evidence["prologue"]["kind"], "frame")
        self.assertEqual(evidence["prologue"]["frame_size"], 0x140)
        self.assertEqual(evidence["terminal_epilogue"]["frame_size"], 0x140)
        self.assertEqual(evidence["outside_static_targets"], [])
        self.assertEqual(evidence["direct_jal_callers"], [0x800053F4])

    def test_hud_split_fragments_have_no_independent_static_or_pointer_entry(self):
        for name in ("func_80053FCC", "func_800543FC"):
            with self.subTest(fragment=name):
                evidence = self.historical_evidence(name)
                self.assertNotIn(name, self.analysis.functions)
                self.assertEqual(evidence["prologue"]["kind"], "none")
                self.assertEqual(evidence["direct_jal_callers"], [])
                self.assertEqual(evidence["stored_address_refs"], [])
                self.assertEqual(evidence["materialized_pointer_refs"], [])
                self.assertEqual(evidence["jump_table_refs"], [])
                self.assertIn("func_80050860", evidence["containing_symbols"])

    def test_materialized_pointer_scan_finds_known_indirect_entries(self):
        boot_thread = self.evidence("BootIdleThread")
        voice_handler = self.evidence("func_8007699C")
        self.assertTrue(boot_thread["materialized_pointer_refs"])
        self.assertTrue(voice_handler["materialized_pointer_refs"])

    def test_overlap_entry_has_an_independent_direct_caller(self):
        evidence = self.evidence("func_80037780")
        self.assertIn(0x80016FD0, evidence["direct_jal_callers"])
        # func_80036854 used to be declared long enough to cover it.
        self.assertEqual(evidence["containing_symbols"], [])
        self.assertEqual(evidence["outside_static_targets"], [])

    def test_brake_light_part_builder_is_a_separate_live_leaf(self):
        # An oversized func_80011F70 used to cover this leaf, so it was stubbed
        # and braking cars never got the part that times their brake latch.
        evidence = self.evidence("func_80012E7C")
        self.assertEqual(evidence["direct_jal_callers"], [0x80029320])
        self.assertEqual(evidence["containing_symbols"], [])
        self.assertEqual(evidence["outside_static_targets"], [])
        self.assertEqual(evidence["terminal_epilogue"]["kind"], "leaf_return")
        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        self.assertNotIn("func_80012E7C", config["patches"]["stubs"])

    def test_stored_address_scan_distinguishes_struct_fields_and_jump_tables(self):
        struct_refs = self.evidence("func_8003E698")["stored_address_refs"]
        self.assertTrue(struct_refs)
        self.assertFalse(any(ref["table_like"] for ref in struct_refs))
        table_refs = self.analysis.stored_refs_for(0x80003214)
        self.assertTrue(table_refs)
        self.assertTrue(any(ref["table_like"] for ref in table_refs))

    def assert_single_frame_owner(self, evidence):
        self.assertEqual(evidence["prologue"]["kind"], "frame", evidence["name"])
        frame_size = evidence["prologue"]["frame_size"]
        self.assertEqual(evidence["outside_static_targets"], [], evidence["name"])
        self.assertEqual(evidence["nested_prologues"], [], evidence["name"])
        self.assertEqual(len(evidence["return_shapes"]), 1, evidence["name"])
        epilogue = evidence["return_shapes"][0]
        self.assertEqual(epilogue["frame_size"], frame_size, evidence["name"])
        for padding in range(epilogue["address"] + 8, evidence["end"], 4):
            self.assertEqual(self.analysis.read_word(padding), 0, evidence["name"])

    def historical_evidence(self, name):
        vram, size = historical_declarations()[name]
        return self.analysis.evidence_at(vram, size, name)

    def test_split_absorption_evidence_is_recomputed_from_the_rom(self):
        for owner_name, (_head, _size, tails) in PROVEN_SPLIT_MERGES.items():
            owner = self.evidence(owner_name)
            with self.subTest(owner=owner_name):
                self.assert_single_frame_owner(owner)
            for tail_name in tails:
                with self.subTest(owner=owner_name, fragment=tail_name):
                    fragment = self.historical_evidence(tail_name)
                    self.assertLessEqual(owner["vram"], fragment["vram"])
                    self.assertLessEqual(fragment["end"], owner["end"])
                    self.assertEqual(fragment["prologue"]["kind"], "none")
                    self.assertEqual(fragment["direct_jal_callers"], [])
                    self.assertEqual(fragment["materialized_pointer_refs"], [])
                    self.assertEqual(fragment["stored_address_refs"], [])
                    self.assertEqual(fragment["jump_table_refs"], [])
                    self.assertEqual(fragment["range_control_refs"]["calls"], [])
                    external = [
                        ref for ref in fragment["range_control_refs"]["branches"]
                        if not owner["vram"] <= ref["site"] < owner["end"]
                    ]
                    self.assertEqual(external, [])

    def test_epilogue_boundary_evidence_preserves_independent_nested_helpers(self):
        for owner_name, correction in EPILOGUE_SPLIT_CORRECTIONS.items():
            with self.subTest(owner=owner_name):
                declared = self.evidence(owner_name)
                owner = self.analysis.evidence_at(
                    declared["vram"], correction["size"], owner_name,
                )
                helper = self.evidence(correction["helper"])
                self.assert_single_frame_owner(owner)
                self.assertEqual(owner["end"], helper["vram"])
                self.assertEqual(helper["prologue"]["kind"], "frame")
                self.assertEqual(helper["outside_static_targets"], [])
                self.assertTrue(helper["direct_jal_callers"])
                self.assertEqual(len(helper["return_shapes"]), 1)
                self.assertEqual(
                    helper["return_shapes"][0]["frame_size"],
                    helper["prologue"]["frame_size"],
                )
                for tail_name in correction["tails"]:
                    with self.subTest(owner=owner_name, fragment=tail_name):
                        fragment = self.historical_evidence(tail_name)
                        self.assertEqual(fragment["prologue"]["kind"], "none")
                        self.assertEqual(fragment["direct_jal_callers"], [])
                        self.assertEqual(fragment["materialized_pointer_refs"], [])
                        self.assertEqual(fragment["stored_address_refs"], [])
                        unexplained_calls = [
                            ref for ref in fragment["range_control_refs"]["calls"]
                            if ref["target"] != helper["vram"]
                        ]
                        self.assertEqual(unexplained_calls, [])
                        before_helper = [
                            ref for ref in fragment["range_control_refs"]["branches"]
                            if ref["target"] < helper["vram"]
                        ]
                        external = [
                            ref for ref in before_helper
                            if not owner["vram"] <= ref["site"] < owner["end"]
                        ]
                        self.assertEqual(external, [])

    def assert_additional_owner_shape(self, evidence, shape):
        self.assertEqual(evidence["outside_static_targets"], [], evidence["name"])
        if shape == "frame":
            self.assertEqual(evidence["prologue"]["kind"], "frame", evidence["name"])
            self.assertEqual(evidence["nested_prologues"], [], evidence["name"])
            self.assertEqual(len(evidence["return_shapes"]), 1, evidence["name"])
            self.assertEqual(
                evidence["return_shapes"][0]["frame_size"],
                evidence["prologue"]["frame_size"],
                evidence["name"],
            )
            return
        if shape == "leaf":
            self.assertEqual(evidence["prologue"]["kind"], "none", evidence["name"])
            self.assertEqual(evidence["nested_prologues"], [], evidence["name"])
            self.assertTrue(evidence["return_shapes"], evidence["name"])
            self.assertTrue(
                all(shape["frame_size"] == 0 for shape in evidence["return_shapes"]),
                evidence["name"],
            )
            self.assertEqual(evidence["direct_jal_edges"], [], evidence["name"])
            return
        if shape == "delayed_frame":
            self.assertEqual(evidence["prologue"]["kind"], "none", evidence["name"])
            self.assertEqual(len(evidence["nested_prologues"]), 1, evidence["name"])
            frame_size = evidence["nested_prologues"][0]["frame_size"]
            self.assertEqual(len(evidence["return_shapes"]), 1, evidence["name"])
            self.assertEqual(evidence["return_shapes"][0]["frame_size"], frame_size, evidence["name"])
            return
        raise AssertionError(f"unknown owner shape {shape!r}")

    def test_additional_split_absorption_evidence_is_recomputed_from_the_rom(self):
        for owner_name, correction in ADDITIONAL_SPLIT_CORRECTIONS.items():
            owner = self.evidence(owner_name)
            with self.subTest(owner=owner_name):
                self.assert_additional_owner_shape(owner, correction["shape"])
            for tail_name in correction["tails"]:
                with self.subTest(owner=owner_name, fragment=tail_name):
                    fragment = self.historical_evidence(tail_name)
                    self.assertLessEqual(owner["vram"], fragment["vram"])
                    if tail_name in correction["straddling"]:
                        self.assertLess(fragment["vram"], owner["end"])
                        self.assertGreater(fragment["end"], owner["end"])
                    else:
                        self.assertLessEqual(fragment["end"], owner["end"])
                    self.assertEqual(fragment["prologue"]["kind"], "none")
                    self.assertEqual(fragment["direct_jal_callers"], [])
                    self.assertEqual(fragment["materialized_pointer_refs"], [])
                    self.assertEqual(fragment["stored_address_refs"], [])
                    self.assertEqual(fragment["jump_table_refs"], [])
                    interior_calls = [
                        ref for ref in fragment["range_control_refs"]["calls"]
                        if ref["target"] < owner["end"]
                    ]
                    self.assertEqual(interior_calls, [])
                    owner_part_branches = [
                        ref for ref in fragment["range_control_refs"]["branches"]
                        if ref["target"] < owner["end"]
                    ]
                    external = [
                        ref for ref in owner_part_branches
                        if not owner["vram"] <= ref["site"] < owner["end"]
                    ]
                    self.assertEqual(external, [])

    def test_remaining_queue_helper_cannot_close_by_absorbing_only_its_tail(self):
        head = self.evidence("func_8007D874")
        tail = self.evidence("func_8007D890")
        dispatcher_start = self.evidence("func_8007D520")["vram"]
        dispatcher = self.evidence("func_8007D660")
        self.assertEqual(len(head["direct_jal_callers"]), 14)
        self.assertTrue(all(
            dispatcher_start <= site < dispatcher["end"]
            for site in head["direct_jal_callers"]
        ))
        self.assertEqual(tail["direct_jal_callers"], [])
        self.assertEqual(self.analysis.read_word(0x8007CD20), 0x02400008)
        merged = self.analysis.evidence_at(
            head["vram"], 0x8007CD50 - head["vram"], "hypothetical_queue_helper",
        )
        self.assertEqual(merged["outside_static_targets"], [0x8007CC44])
        self.assertTrue(dispatcher["vram"] <= 0x8007CC44 < dispatcher["end"])

    def test_remaining_context_save_entry_is_independent_kernel_control_flow(self):
        evidence = self.evidence("func_8007D95C")
        self.assertEqual(evidence["direct_jal_callers"], [
            0x800734BC, 0x8007372C, 0x800744B0, 0x80074F44, 0x8007EF00, 0x800854E8,
        ])
        self.assertEqual(self.analysis.read_word(0x8007CD64), 0x40086000)
        self.assertEqual(self.analysis.read_word(0x8007CD74) >> 26, 0x3F)
        self.assertEqual(self.analysis.read_word(0x8007D02C), 0x42000018)
        # It continues in func_8007DAB4, which picks the next thread.
        self.assertEqual(evidence["outside_static_targets"], [0x8007CEB4])
        for helper_name in ("func_8007DA5C", "func_8007DAA4", "func_8007DAB4"):
            with self.subTest(helper=helper_name):
                self.assertTrue(self.evidence(helper_name)["direct_jal_callers"])

    def test_generation_inputs_apply_every_additional_split_merge(self):
        generator = load_generator()
        for owner_name, correction in ADDITIONAL_SPLIT_CORRECTIONS.items():
            with self.subTest(owner=owner_name):
                self.assertIn(correction["head"], generator.SPLIT_MERGES)
                actual_size, actual_tails = generator.SPLIT_MERGES[correction["head"]]
                self.assertEqual(actual_size, correction["size"])
                self.assertEqual(tuple(actual_tails), correction["tails"])
                if correction["unstub"] and not correction.get("extra"):
                    self.assertIn(correction["head"], generator.UNSTUB)
                if correction.get("extra"):
                    self.assertIn(
                        (correction["head"], int(correction["head"].removeprefix("func_"), 16), correction["size"], "emit"),
                        generator.EXTRA_FUNCS,
                    )

    def test_generated_table_applies_additional_split_merges(self):
        import tomllib

        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        stubs = set(config["patches"]["stubs"])
        registry = tomllib.loads((ROOT / "decompilation.toml").read_text(encoding="utf-8"))
        # Guest source replaces some of these bodies, and the generator then skips them.
        ignored = set(config["patches"]["ignored"]) - {entry["symbol"] for entry in registry["replacement"]}
        for owner_name, correction in ADDITIONAL_SPLIT_CORRECTIONS.items():
            with self.subTest(owner=owner_name):
                self.assertEqual(self.analysis.functions[owner_name][1], correction["size"])
                for tail_name in correction["tails"]:
                    self.assertNotIn(tail_name, self.analysis.functions)
                if correction["unstub"]:
                    self.assertNotIn(owner_name, stubs)
                    self.assertNotIn(owner_name, ignored)

    def test_generation_inputs_apply_every_proven_split_merge(self):
        generator = load_generator()
        for owner_name, (head, size, tails) in PROVEN_SPLIT_MERGES.items():
            with self.subTest(owner=owner_name):
                self.assertIn(head, generator.SPLIT_MERGES)
                actual_size, actual_tails = generator.SPLIT_MERGES[head]
                self.assertEqual(actual_size, size)
                self.assertEqual(tuple(actual_tails), tails)
        for owner_name, correction in EPILOGUE_SPLIT_CORRECTIONS.items():
            with self.subTest(owner=owner_name):
                self.assertIn(owner_name, generator.SPLIT_MERGES)
                actual_size, actual_tails = generator.SPLIT_MERGES[owner_name]
                self.assertEqual(actual_size, correction["size"])
                self.assertEqual(tuple(actual_tails), correction["tails"])

    def test_generated_table_drops_absorbed_tails_and_keeps_independent_entries(self):
        for owner_name, (_head, size, tails) in PROVEN_SPLIT_MERGES.items():
            with self.subTest(owner=owner_name):
                self.assertEqual(self.analysis.functions[owner_name][1], size)
                for tail_name in tails:
                    self.assertNotIn(tail_name, self.analysis.functions)
        for owner_name, correction in EPILOGUE_SPLIT_CORRECTIONS.items():
            with self.subTest(owner=owner_name):
                owner_vram, owner_size, _, _ = self.analysis.functions[owner_name]
                self.assertEqual(owner_size, correction["size"])
                self.assertEqual(
                    owner_vram + owner_size,
                    self.analysis.functions[correction["helper"]][0],
                )
                self.assertIn(correction["helper"], self.analysis.functions)
                for tail_name in correction["tails"]:
                    self.assertNotIn(tail_name, self.analysis.functions)

    def test_force_stub_file_no_longer_lists_absorbed_split_fragments(self):
        force_names = set(self.analysis.force_stub_names(ROOT / "force_stub.txt"))
        absorbed = {
            tail
            for _head, _size, tails in PROVEN_SPLIT_MERGES.values()
            for tail in tails
        }
        absorbed.update(
            tail
            for correction in EPILOGUE_SPLIT_CORRECTIONS.values()
            for tail in correction["tails"]
        )
        absorbed.update(
            tail
            for correction in ADDITIONAL_SPLIT_CORRECTIONS.values()
            for tail in correction["tails"]
        )
        self.assertEqual(force_names & absorbed, set())


if __name__ == "__main__":
    unittest.main()
