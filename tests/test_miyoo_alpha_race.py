"""Both Miyoo drawing threads may look up a texture's least alpha at once."""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tests.miyoo_renderer_build import CC, FLAGS, ROOT

SANITIZE = ["-g", "-fsanitize=thread"]


def run_sanitized(directory, name, arguments):
    """Build and run a program. ThreadSanitizer needs address randomisation off on newer kernels."""
    executable = Path(directory) / name
    build = subprocess.run([CC, *SANITIZE, *arguments, "-o", str(executable), "-lm", "-lpthread"],
                           capture_output=True, text=True)
    if build.returncode:
        return build
    return subprocess.run(["setarch", "-R", str(executable)], capture_output=True, text=True, timeout=60)


class MiyooAlphaRaceTests(unittest.TestCase):
    @unittest.skipUnless(CC and sys.platform == "linux" and shutil.which("setarch"), "Linux and a C compiler are required")
    def test_two_threads_share_the_least_alpha_cache(self):
        with tempfile.TemporaryDirectory() as directory:
            trivial = Path(directory) / "trivial.c"
            trivial.write_text("int main(void) { return 0; }\n", encoding="utf-8")
            if run_sanitized(directory, "trivial", [str(trivial)]).returncode:
                self.skipTest("ThreadSanitizer does not work here")
            run = run_sanitized(directory, "race", [*FLAGS, str(ROOT / "tests/test_miyoo_alpha_race.c"),
                                                    str(ROOT / "miyoo/hh/gfx/gfx_cc.c")])
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
