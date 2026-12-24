"""Compare the patched TMEM texture hasher with the pinned one."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import patched_file

ROOT = Path(__file__).resolve().parents[1]
RT64 = ROOT / "lib/rt64"
HASHER = "src/common/rt64_tmem_hasher.h"


@unittest.skipUnless((RT64 / ".git").exists(), "RT64 submodule not initialized")
@unittest.skipUnless(shutil.which("g++"), "g++ needed for TMEM hash fixture")
class TMEMHashTests(unittest.TestCase):
    def test_every_hash_version_matches_the_pinned_hasher(self):
        with tempfile.TemporaryDirectory(prefix="lambo-tmem-hash-") as temporary:
            tree = Path(temporary)
            subprocess.run(["git", "init", "-q", str(tree)], check=True, capture_output=True)
            patched = patched_file(RT64, HASHER, tree)
            pinned = subprocess.check_output(["git", "show", f"HEAD:{HASHER}"], cwd=RT64, text=True)
            self.assertNotEqual(patched, pinned)
            # MinGW needs patch 0005's bit scan, so both hashers share the patched one.
            pinned = pinned[pinned.index("namespace RT64"):].replace("TMEMHasher", "PinnedTMEMHasher")
            scan = patched[patched.index("static unsigned bitScanForward64"):patched.index("namespace RT64")]
            (tree / "pinned_hasher.h").write_text(
                "#pragma once\n" + scan.replace("bitScanForward64", "pinnedBitScanForward64")
                + pinned.replace("bitScanForward64", "pinnedBitScanForward64"), encoding="utf-8")
            exe = tree / ("fixture.exe" if os.name == "nt" else "fixture")
            build = subprocess.run([
                "g++", "-std=c++17", "-O2", "-I", str(tree), "-I", str(tree / "src"),
                "-I", str(RT64 / "src"), "-I", str(RT64 / "src/contrib"),
                str(ROOT / "tests/fixtures/rt64_tmem_hash.cpp"), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run([str(exe), "--benchmark"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("TMEM hash equivalence passed", result.stdout)
            if os.environ.get("LAMBO_TEST_BENCHMARK"):
                print(result.stdout)


if __name__ == "__main__":
    unittest.main()
