"""Compile and run the Miyoo build's in-between pictures (60 FPS)."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HH = ROOT / "miyoo/hh"
GCC = shutil.which("gcc") if sys.platform.startswith("linux") and sys.maxsize > 2**32 else None


class MiyooInterpTests(unittest.TestCase):
    @unittest.skipUnless(GCC, "needs gcc on 64-bit Linux")
    def test_in_between_pictures(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "test"
            build = subprocess.run([GCC, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                                    "-Wno-pedantic", "-fsanitize=address,undefined", "-DHH_INTERP_TEST", "-I", str(HH),
                                    *map(str, [ROOT / "tests/test_miyoo_interp.c", HH / "hh_interp.c"]),
                                    "-lm", "-o", str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
