"""Compile and run the Miyoo build's controller and Controller Pak answers."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CC = shutil.which("gcc") or shutil.which("clang") or shutil.which("cc")


class MiyooJoybusTests(unittest.TestCase):
    @unittest.skipUnless(CC, "a host C compiler is required")
    def test_joybus_answers(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "miyoo-joybus.exe"
            build = subprocess.run([CC, "-std=c99", "-Wall", "-Wextra", "-Werror",
                                    str(ROOT / "tests/test_miyoo_joybus.c"),
                                    "-o", str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
