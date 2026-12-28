"""The release workflow builds, gates, smoke-tests and publishes the Miyoo package."""
import json
import os
import re
import subprocess
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = (ROOT / ".github/workflows/build-release.yml").read_text(encoding="utf-8")


def job(name):
    start = WORKFLOW.index(f"\n  {name}:\n")
    following = re.search(r"\n  [a-z][a-z0-9-]*:\n", WORKFLOW[start + 1:])
    end = start + 1 + following.start() if following else len(WORKFLOW)
    return WORKFLOW[start:end]


class MiyooReleaseJobTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.miyoo = job("build-miyoo")
        cls.release = job("release")

    def test_job_uses_the_pinned_toolchain_and_build_tools(self):
        self.assertIn("needs: validate-release", self.miyoo)
        self.assertIn(
            "https://github.com/shauninman/miyoomini-toolchain-buildroot/releases/download/v0.0.3/miyoomini-toolchain.tar.xz",
            self.miyoo,
        )
        self.assertIn('-C /opt', self.miyoo)
        self.assertIn("/opt/miyoomini-toolchain/usr/bin/arm-linux-gnueabihf-gcc", self.miyoo)
        for dependency in ("cmake", "python3-numpy"):
            self.assertIn(dependency, self.miyoo)

    def test_n64recomp_cache_is_keyed_on_the_pinned_commit(self):
        self.assertIn("uses: actions/cache@v4", self.miyoo)
        self.assertIn("miyoo-build/N64Recomp", self.miyoo)
        self.assertIn("hashFiles('miyoo/N64RECOMP_COMMIT')", self.miyoo)

    def test_rom_is_fetched_and_removed_before_the_upload(self):
        self.assertIn("vars.ROM_ASSETS_REPO", self.miyoo)
        self.assertIn("secrets.ROM_ASSETS_PAT", self.miyoo)
        self.assertIn("rm -rf rom-assets", self.miyoo)
        self.assertIn('rm -f "$ROM_FILENAME" "${{ runner.temp }}/miyoo-build/rom.z64"', self.miyoo)
        self.assertIn('rm -rf rom-assets "${{ runner.temp }}/miyoo-build/gen"', self.miyoo)
        self.assertLess(self.miyoo.index("Place ROM"), self.miyoo.index("Remove ROM and generated output"))
        self.assertLess(self.miyoo.index("Remove ROM and generated output"), self.miyoo.index("- name: Upload artifact"))
        self.assertIn("if-no-files-found: error", self.miyoo)

    def test_setup_package_gates_and_pc_smoke_run_are_wired(self):
        self.assertIn(
            "python3 -m unittest tests.test_gen_miyoo_recomp tests.test_opt_miyoo_recomp tests.test_miyoo_mips64 tests.test_miyoo_mips64_calls tests.test_miyoo_renderer tests.test_miyoo_joybus",
            self.miyoo,
        )
        self.assertIn('miyoo/tools/setup.sh "${{ runner.temp }}/miyoo-build" "$ROM_FILENAME"', self.miyoo)
        self.assertIn("PLAT=pc", self.miyoo)
        self.assertIn("LAMBO_EXIT_AT=600", self.miyoo)
        self.assertIn("LAMBO_NOPACE=1", self.miyoo)
        self.assertIn("build/hh-pc/lamborghini", self.miyoo)
        self.assertIn('export HH_VERSION="$(git rev-parse --short HEAD)"', self.miyoo)
        self.assertIn(
            'miyoo/tools/build_miyoo.sh "${{ runner.temp }}/miyoo-build" "dist/AutomobiliLamborghini-miyoo.zip"',
            self.miyoo,
        )
        self.assertLess(self.miyoo.index("Build recompiled inputs"), self.miyoo.index("Smoke test the 32-bit PC build"))
        self.assertLess(self.miyoo.index("Smoke test the 32-bit PC build"), self.miyoo.index("Build and gate Miyoo package"))

        build_script = (ROOT / "miyoo/tools/build_miyoo.sh").read_text(encoding="utf-8")
        self.assertIn("set -euo pipefail", build_script)
        for gate in ("gate V:", "gate 2:", "gate M:", "gate 3:"):
            self.assertIn(gate, build_script)

    def test_the_miyoo_program_carries_the_project_version(self):
        script = (ROOT / "miyoo/tools/build_miyoo.sh").read_text(encoding="utf-8")
        line = next(line for line in script.splitlines() if line.startswith("REL="))
        version = re.search(r"project\(lamborghini_modern VERSION ([0-9.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")).group(1)
        environment = {name: value for name, value in os.environ.items() if name != "HH_RELEASE"}
        shown = subprocess.run(
            ["bash", "-s"], input=f'HERE=miyoo\n{line}\nprintf %s "$REL"\n'.encode(),
            cwd=ROOT, env=environment, check=True, capture_output=True, timeout=30,
        ).stdout.decode()
        self.assertEqual(shown, version)

    def test_arm_build_runs_every_way_of_drawing_before_the_upload(self):
        command = 'miyoo/tools/smoke_arm.sh "${{ runner.temp }}/miyoo-build"'
        self.assertIn("qemu-user", self.miyoo)
        self.assertLess(self.miyoo.index("Build and gate Miyoo package"), self.miyoo.index(command))
        self.assertLess(self.miyoo.index(command), self.miyoo.index("Remove ROM and generated output"))
        script = (ROOT / "miyoo/tools/smoke_arm.sh").read_text(encoding="utf-8")
        for variant in ("LAMBO_FRAMEQ=0", "LAMBO_FQREFUSE=3", "LAMBO_TEXPAD=0", "LAMBO_THREADS=1", "LAMBO_PRESCOPY=1"):
            self.assertIn(variant, script)

    def test_release_attaches_the_miyoo_package(self):
        self.assertIn(
            "needs: [validate-release, build-linux, build-windows, build-android, build-miyoo, build-ps5, package-hd-textures]",
            self.release,
        )
        self.assertIn("artifacts/lamborghini-recomp-miyoo/AutomobiliLamborghini-miyoo.zip", self.release)
        self.assertIn("name: lamborghini-recomp-miyoo", self.miyoo)
        self.assertIn("Miyoo Mini: experimental ZIP package, AutomobiliLamborghini-miyoo.zip.", self.release)

    def test_release_verifier_and_documentation_include_the_package(self):
        verifier = (ROOT / ".claude/skills/release/scripts/verify-release.sh").read_text(encoding="utf-8")
        self.assertIn('"AutomobiliLamborghini-miyoo.zip"', verifier)
        notes_template = (ROOT / ".claude/skills/release/references/release-notes-template.md").read_text(encoding="utf-8")
        self.assertIn(
            "https://github.com/alondero/automobililamborghini-recomp/blob/<TAG>/docs/MIYOO.md",
            notes_template,
        )
        self.assertNotIn("](../../../../docs/MIYOO.md)", notes_template)
        miyoo_doc = (ROOT / "docs/MIYOO.md").read_text(encoding="utf-8")
        self.assertIn("https://github.com/alondero/automobililamborghini-recomp/releases/latest", miyoo_doc)
        building = (ROOT / "BUILDING.md").read_text(encoding="utf-8")
        self.assertIn("docs/MIYOO.md#build", building)
        metadata = json.loads((ROOT / ".recomp.json").read_text(encoding="utf-8"))
        self.assertIn("Miyoo Mini", metadata["targets"])


if __name__ == "__main__":
    unittest.main()
