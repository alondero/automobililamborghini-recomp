"""Compile and run the Miyoo renderer's ROM-free pixel helpers."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CC = shutil.which("gcc") or shutil.which("clang") or shutil.which("cc")


class MiyooRendererTests(unittest.TestCase):
    @unittest.skipUnless(CC, "a host C compiler is required")
    def test_video_gamma_and_clamped_tile_fold(self):
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "miyoo-renderer.exe"
            build = subprocess.run([CC, "-std=c99", "-Wall", "-Wextra", "-Werror",
                                    str(ROOT / "tests/test_miyoo_renderer.c"),
                                    "-o", str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
