"""Decompilation registry, measurement, and generated-report checks."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from tools.build_decompilation_progress import (
    ROOT,
    ReportError,
    build_report,
    load_definition,
    replacement_symbol_list,
)

CONFIG = ROOT / "decompilation.toml"
REPORT = ROOT / "docs" / "decompilation-progress" / "index.html"
EXPECTED_REPLACEMENTS = [
    "func_8006B470",
    "func_8003F40C",
    "func_8003F56C",
    "func_800427D4",
    "func_80019D20",
    "func_8002D37C",
    "func_8000A6C0",
    "func_80050860",
    "func_800030F8",
    "func_8001EC1C",
    "func_80042270",
    "func_80032450",
    "boot_pad_apply_calibration",
    "func_8005AC84",
    "func_8002622C",
    "func_8002AE94",
    "func_80011F70",
    "func_800170C4",
    "func_80009158",
    "func_80028250",
    "func_80038D6C",
    "func_80011710",
    "func_80011ADC",
    "func_80012E7C",
    "func_800131A8",
    "func_80013328",
    "func_80029DCC",
    "func_8002A070",
    "func_8002807C",
    "func_80014D50",
    "func_80037780",
    "func_80037BC0",
    "func_8000637C",
    "func_80010ED4",
    "func_80014100",
    "func_80014390",
    "func_8005A7B0",
    "func_800583B8",
    "func_80058614",
    "func_80058770",
    "func_8006D6C0",
    "func_8006D8A4",
    "func_8006E26C",
    "func_8006E450",
    "func_80070E48",
    "func_800389A4",
    "func_80006018", "func_800256C0", "func_800400EC", "func_800401F0", "func_80041538",
    "func_80025834", "func_8002A228", "func_800657CC", "func_8003CD84",
    "func_800152BC", "func_800165FC", "func_8000F068", "func_800102D8", "func_80036854",
    "func_8004384C", "func_8004C070", "func_80054FFC", "func_80059C2C",
    "func_800028D0", "BootLoadInitialAssets", "func_80066F84", "func_800670BC", "func_800671F8",
    "func_800673A0", "func_80066EB4", "func_8003E998", "func_8003EA34", "func_80044E2C",
    "func_80068390", "func_80056318", "func_80060DE4", "func_80071A10", "func_80045BDC",
]
EXPECTED_ABSORBED = {
    "func_800577B8": "func_80056318",
    "func_80057864": "func_80056318",
    "func_80057930": "func_80056318",
    "func_80057A14": "func_80056318",
    "func_80057B70": "func_80056318",
    "func_80058048": "func_80056318",
    "func_80047AD8": "func_80045BDC",
    "func_80048424": "func_80045BDC",
    "func_800670F0": "func_800670BC",
    "func_80044FDC": "func_80044E2C",
    "func_8002A294": "func_8002A228",
    "func_8003DD40": "func_8003CD84",
    "func_8005A084": "func_80059C2C",
    "func_80055718": "func_80054FFC",
    "func_8004C0B4": "func_8004C070",
    "func_8004C868": "func_8004C070",
    "func_8004CB34": "func_8004C070",
    "func_8004422C": "func_8004384C",
    "func_800448DC": "func_8004384C",
    "func_80036B80": "func_80036854",
    "func_80036FC0": "func_80036854",
    "func_8003735C": "func_80036854",
    "func_80037510": "func_80036854",
    "func_8003F5F0": "func_8003F56C",
    "func_80042C4C": "func_800427D4",
    "func_8001E01C": "func_80019D20",
    "func_80035C54": "func_80032450",
    "func_80008208": "boot_pad_apply_calibration",
    "func_80008290": "boot_pad_apply_calibration",
    "func_800082CC": "boot_pad_apply_calibration",
    "func_80008408": "boot_pad_apply_calibration",
    "func_80008558": "boot_pad_apply_calibration",
    "func_8005DA60": "func_8005AC84",
    "func_8005DC6C": "func_8005AC84",
    "func_8005DFF4": "func_8005AC84",
    "func_8005E104": "func_8005AC84",
    "func_8005E2A0": "func_8005AC84",
    "func_8005E52C": "func_8005AC84",
    "func_80027650": "func_8002622C",
    "func_8002C77C": "func_8002AE94",
    "func_80012728": "func_80011F70",
    "func_800291CC": "func_80028250",
    "func_80029470": "func_80028250",
    "func_80029628": "func_80028250",
    "func_8003C184": "func_80038D6C",
    "func_80013388": "func_80013328",
    "func_80013500": "func_80013328",
    "func_80013790": "func_80013328",
    "func_800377A8": "func_80037780",
    "func_80037898": "func_80037780",
    "func_80037DA4": "func_80037BC0",
    "func_80010EDC": "func_80010ED4",
    "func_80011370": "func_80010ED4",
    "func_80014150": "func_80014100",
    "func_80014444": "func_80014390",
    "func_80058964": "func_80058770",
    "func_8006D850": "func_8006D6C0",
    "func_8006DA30": "func_8006D8A4",
}


class RegistryTests(unittest.TestCase):
    def test_registry_is_valid_and_lists_the_current_complete_replacements(self):
        definition = load_definition(CONFIG)
        self.assertEqual(definition["schema_version"], 1)
        self.assertEqual(replacement_symbol_list(CONFIG), EXPECTED_REPLACEMENTS)
        for entry in definition["replacement"]:
            with self.subTest(symbol=entry["symbol"]):
                self.assertTrue((ROOT / entry["source"]).is_file())
                self.assertTrue((ROOT / entry["documentation"]).is_file())
                self.assertIn(entry["status"], {"behavioral", "matching"})

    def test_generation_scripts_consume_the_same_primary_symbols(self):
        sys.path.insert(0, str(ROOT / "scripts"))
        self.addCleanup(lambda: sys.path.remove(str(ROOT / "scripts")))
        import gen_jp_syms_toml
        import gen_syms_toml

        self.assertEqual(gen_syms_toml.load_guest_source_replacements(), EXPECTED_REPLACEMENTS)
        self.assertEqual(set(gen_jp_syms_toml.USA_ONLY_SOURCE_REPLACEMENTS), set(EXPECTED_REPLACEMENTS))

    def test_usa_generation_ignores_the_replaced_original_bodies(self):
        import tomllib

        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        self.assertEqual(len(config["patches"]["ignored"]), len(set(config["patches"]["ignored"])))
        self.assertEqual(len(config["patches"]["stubs"]), len(set(config["patches"]["stubs"])))
        ignored = set(config["patches"]["ignored"])
        stubs = set(config["patches"]["stubs"])
        for name in EXPECTED_REPLACEMENTS:
            with self.subTest(symbol=name):
                self.assertIn(name, ignored)
                self.assertNotIn(name, stubs)

    def test_absorbed_split_fragments_are_explicit(self):
        definition = load_definition(CONFIG)
        actual = {
            absorbed: entry["symbol"]
            for entry in definition["replacement"]
            for absorbed in entry.get("absorbs", [])
        }
        self.assertEqual(actual, EXPECTED_ABSORBED)

    def test_absorbed_split_fragments_are_ignored_not_stale_stubs(self):
        import tomllib

        config = tomllib.loads((ROOT / "lamborghini.us.toml").read_text(encoding="utf-8"))
        stubs = set(config["patches"]["stubs"])
        ignored = set(config["patches"]["ignored"])
        force_names = {
            line.split("#", 1)[0].strip().split()[0]
            for line in (ROOT / "force_stub.txt").read_text(encoding="utf-8").splitlines()
            if line.split("#", 1)[0].strip()
        }
        for absorbed in EXPECTED_ABSORBED:
            with self.subTest(absorbed=absorbed):
                self.assertIn(absorbed, ignored)
                self.assertNotIn(absorbed, stubs)
                self.assertNotIn(absorbed, force_names)

    def test_invalid_status_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "bad.toml"
            path.write_text(
                (CONFIG.read_text(encoding="utf-8")).replace('status = "behavioral"', 'status = "partial"', 1),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "status must be one of"):
                load_definition(path)


class ReportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.report, cls.output, cls.documentation, cls.root = build_report(CONFIG)

    def test_current_progress_totals_are_recomputed_from_inputs(self):
        totals = self.report["totals"]
        self.assertEqual(totals["declaredFunctions"], 915)
        self.assertEqual(totals["absorbedFunctions"], 58)
        self.assertEqual(totals["functions"], 857)
        self.assertEqual(totals["sourceFunctions"], 79)
        self.assertEqual(totals["matchingFunctions"], 0)
        self.assertEqual(totals["declaredBytes"], 661776)
        self.assertEqual(totals["duplicatedDeclaredBytes"], 112140)
        self.assertEqual(totals["uniqueCodeBytes"], 549636)
        self.assertEqual(totals["sectionBytes"], 550544)
        self.assertEqual(totals["sourceBytes"], 350940)
        self.assertEqual(totals["unclassifiedBytes"], 908)
        self.assertEqual(totals["mixedSourceBytes"], 0)
        self.assertAlmostEqual(totals["functionPercent"], 79 / 857 * 100)
        self.assertAlmostEqual(totals["sourcePercent"], 350940 / 549636 * 100)

    def test_absorbed_fragments_do_not_steal_area_or_count_as_remaining(self):
        functions = {function["name"]: function for function in self.report["functions"]}
        for absorbed, owner in EXPECTED_ABSORBED.items():
            with self.subTest(absorbed=absorbed):
                self.assertEqual(functions[absorbed]["status"], "absorbed")
                self.assertEqual(functions[absorbed]["absorbedBy"], owner)
                self.assertFalse(functions[absorbed]["tracked"])
                self.assertEqual(functions[absorbed]["weight"], 0)
        for name in EXPECTED_REPLACEMENTS:
            with self.subTest(source=name):
                self.assertEqual(functions[name]["weight"], functions[name]["size"])

    def test_memory_and_weight_cover_unique_code_without_double_counting(self):
        totals = self.report["totals"]
        memory_total = sum(segment["size"] for segment in self.report["memory"])
        self.assertEqual(memory_total, totals["sectionBytes"])
        self.assertAlmostEqual(
            sum(function["weight"] for function in self.report["functions"]),
            totals["uniqueCodeBytes"],
            places=2,
        )
        state_sizes = {}
        for segment in self.report["memory"]:
            state_sizes[segment["state"]] = state_sizes.get(segment["state"], 0) + segment["size"]
        self.assertEqual(state_sizes["source"], totals["sourceBytes"])
        self.assertNotIn("mixed-source", state_sizes)

    def test_multiple_sections_are_supported_for_reuse(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "docs").mkdir()
            (root / "docs" / "decompilation.md").write_text("# fixture\n", encoding="utf-8")
            (root / "symbols.toml").write_text(
                """[[section]]
name = ".text"
rom = 0x1000
vram = 0x80000400
size = 0x100
functions = [
    { name = "one", vram = 0x80000400, size = 0x40 },
]

[[section]]
name = ".overlay"
rom = 0x2000
vram = 0x80000400
size = 0x100
functions = [
    { name = "two", vram = 0x80000400, size = 0x40 },
]
""",
                encoding="utf-8",
            )
            (root / "recompile.toml").write_text("[patches]\nstubs = []\nignored = []\n", encoding="utf-8")
            (root / "decompilation.toml").write_text(
                """schema_version = 1
[project]
name = "Fixture"
target = "Fixture target"
method = "Fixture method"
symbols = "symbols.toml"
recompile_config = "recompile.toml"
documentation = "docs/decompilation.md"
[report]
output = "docs/progress/index.html"
title = "Fixture progress"
[[replacement]]
symbol = "one"
label = "One"
unit = "fixture"
status = "behavioral"
source = "one.c"
documentation = "docs/decompilation.md"
verification = "fixture oracle"

[[replacement]]
symbol = "two"
label = "Two"
unit = "fixture"
status = "behavioral"
source = "two.c"
documentation = "docs/decompilation.md"
verification = "fixture oracle"
""",
                encoding="utf-8",
            )
            (root / "one.c").write_text("void one(void) {}\n", encoding="utf-8")
            (root / "two.c").write_text("void two(void) {}\n", encoding="utf-8")
            report, output, documentation, project_root = build_report(root / "decompilation.toml")
            self.assertEqual(len(report["sections"]), 2)
            self.assertEqual(report["totals"]["sourceBytes"], 0x80)
            self.assertEqual(report["totals"]["uniqueCodeBytes"], 0x80)
            self.assertEqual(output, (root / "docs" / "progress" / "index.html").resolve())
            self.assertEqual(project_root, root.resolve())

            bad = root / "bad.toml"
            bad.write_text(
                (root / "decompilation.toml").read_text(encoding="utf-8").replace(
                    'source = "one.c"', 'source = "missing.c"', 1
                ),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "replacement source does not exist"):
                build_report(bad)

            outside = root / "outside.toml"
            outside.write_text(
                (root / "decompilation.toml").read_text(encoding="utf-8").replace(
                    'symbols = "symbols.toml"', 'symbols = "../symbols.toml"', 1
                ),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "escapes the decompilation project"):
                build_report(outside)

            (root / "duplicate-symbols.toml").write_text(
                (root / "symbols.toml").read_text(encoding="utf-8").replace(
                    'name = ".overlay"', 'name = ".text"', 1
                ),
                encoding="utf-8",
            )
            duplicate = root / "duplicate.toml"
            duplicate.write_text(
                (root / "decompilation.toml").read_text(encoding="utf-8").replace(
                    'symbols = "symbols.toml"', 'symbols = "duplicate-symbols.toml"', 1
                ),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ReportError, "duplicate section name"):
                build_report(duplicate)

    def test_generated_report_is_current_and_self_contained(self):
        result = subprocess.run(
            [sys.executable, "tools/build_decompilation_progress.py", "--check"],
            cwd=ROOT,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        html = REPORT.read_text(encoding="utf-8")
        self.assertIn("const REPORT = ", html)
        self.assertNotIn("<script src=", html)
        self.assertNotIn("<link rel=\"stylesheet\"", html)
        self.assertIn("Input digest ", html)


if __name__ == "__main__":
    unittest.main()
