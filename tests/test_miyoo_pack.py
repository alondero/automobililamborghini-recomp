"""The Miyoo zip carries the licence of every project whose code is in its program."""
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = "App/AutomobiliLamborghini/"
LICENCES = {
    "licenses/LICENSE": ROOT / "LICENSE",
    "licenses/LICENSE.miyoo64": ROOT / "miyoo/LICENSE.miyoo64",
    "licenses/LICENSE.N64Recomp": ROOT / "miyoo/hh/recomp/LICENSE.N64Recomp",
}


class MiyooPackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as work:
            build = Path(work) / "build"
            build.mkdir()
            (build / "lamborghini").write_bytes(b"\x7fELF")
            out = Path(work) / "out.zip"
            subprocess.run(
                [sys.executable, str(ROOT / "miyoo/pack/tools/miyoo_pack.py"), str(ROOT / "miyoo/pack/game.json"),
                 "--build", str(build), "-o", str(out)],
                check=True, capture_output=True, text=True, timeout=30,
            )
            with zipfile.ZipFile(out) as package:
                cls.files = {name: package.read(name) for name in package.namelist()}

    def test_licences_ship_unchanged(self):
        for name, source in LICENCES.items():
            with self.subTest(name):
                self.assertIn(APP + name, sorted(self.files))
                self.assertEqual(self.files[APP + name].splitlines(), source.read_bytes().splitlines())

    def test_release_gate_expects_exactly_the_packed_app_files(self):
        script = (ROOT / "miyoo/tools/build_miyoo.sh").read_text(encoding="utf-8")
        listed = re.search(r"want = set\(app \+ f for f in \[(.*?)\]\)", script, re.S)
        self.assertIsNotNone(listed)
        expected = {APP + name for name in re.findall(r"'([^']+)'", listed.group(1))}
        self.assertEqual(expected, {name for name in self.files if name.startswith(APP)})


if __name__ == "__main__":
    unittest.main()
