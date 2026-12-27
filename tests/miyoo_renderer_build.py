"""Build a C test together with the Miyoo renderer's own sources, for the host, and run it."""
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HH = ROOT / "miyoo/hh"
CC = shutil.which("gcc") or shutil.which("clang") or shutil.which("cc")
FLAGS = ["-std=gnu11", "-fsigned-char", "-w", "-D_LANGUAGE_C", "-DF3DEX_GBI", "-DPORT=1", "-DLAMBO=1",
         "-DHH_PORT_LAYER=1", "-DHH_XRAM=1", "-DPORT_RAWCC=1", "-D_GNU_SOURCE", "-DTARGET_HANDHELD=1",
         "-DTARGET_PC=1", "-DHH_NO_SDL=1", "-I", str(HH / "include"), "-I", str(HH / "include/ultra"),
         "-I", str(HH / "kit/platform"), "-I", str(HH), "-I", str(HH / "gfx"),
         "-include", str(HH / "include/hh_game.h")]


def build_and_run(test, *sources):
    """Fail the test case unless the program builds and exits with 0."""
    with tempfile.TemporaryDirectory() as directory:
        executable = Path(directory) / "miyoo-renderer.exe"
        build = subprocess.run([CC, *FLAGS, *(str(ROOT / source) for source in sources), "-o", str(executable), "-lm"],
                               capture_output=True, text=True)
        test.assertEqual(build.returncode, 0, build.stdout + build.stderr)
        run = subprocess.run([str(executable)], capture_output=True, text=True, timeout=60)
        test.assertEqual(run.returncode, 0, run.stdout + run.stderr)
