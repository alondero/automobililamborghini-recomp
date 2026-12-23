"""Compile and run the file part of the Miyoo build's OPTIONS page."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HH = ROOT / "miyoo/hh"
GCC = shutil.which("gcc") if sys.platform.startswith("linux") and sys.maxsize > 2**32 else None


class MiyooOptionsTests(unittest.TestCase):
    @unittest.skipUnless(GCC, "needs gcc on 64-bit Linux")
    def test_the_rest_of_debug_cfg_is_kept(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "test"
            build = subprocess.run([GCC, "-std=gnu11", "-O1", "-w", "-DMIYOO_OPTIONS_TEST",
                                    "-I", str(HH / "kit/platform"),
                                    *map(str, [ROOT / "tests/test_miyoo_options.c",
                                                 HH / "kit/platform/miyoo_options.c"]),
                                    "-lm", "-o", str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
