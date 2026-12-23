"""Compile and run the Miyoo build's answers to the host calls of guest/."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HH = ROOT / "miyoo/hh"
GCC = shutil.which("gcc") if sys.platform.startswith("linux") and sys.maxsize > 2**32 else None


class MiyooSeamTests(unittest.TestCase):
    @unittest.skipUnless(GCC, "needs gcc on 64-bit Linux")
    def test_answers_and_display_list_tags(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "test"
            build = subprocess.run([GCC, "-std=gnu11", "-O1", "-w", "-I", str(HH / "recomp"),
                                    "-I", str(ROOT / "src"), "-I", str(HH), "-I", str(HH / "kit/platform"),
                                    "-I", str(HH / "include"),
                                    *map(str, [ROOT / "tests/test_miyoo_seams.c", HH / "hh_enhance.c",
                                                 HH / "hh_racefield.c", HH / "hh_drawdist.c"]),
                                    "-lm", "-o", str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
