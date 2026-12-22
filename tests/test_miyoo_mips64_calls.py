"""Calls the functions in miyoo/hh/hh_mips64.c through a MIPS context, as the recompiled game does."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from tests.test_miyoo_mips64 import MASK, expected

ROOT = Path(__file__).resolve().parents[1]


class CallTests(unittest.TestCase):
    """The functions in hh_mips64.c: which registers and memory they use, and where they break."""
    BREAKS = {"ull_rem": 0x8007D1D0, "ull_div": 0x8007D20C, "ll_rem": 0x8007D274, "ll_div": 0x8007D2B4,
              "ull_divremi": 0x8007D33C, "ll_mod": 0x8007D3A4}
    OVERFLOWS = {"ll_div": 0x8007D2D0, "ll_mod": 0x8007D3C0}

    def expected(self, name, a, b):
        if name == "ull_divremi":  # the divisor is read as a signed halfword
            d = b & 0xFFFF
            b = (d - 0x10000 if d & 0x8000 else d) & MASK
        if b == 0 and name in self.BREAKS:
            return [0, 0, self.BREAKS[name]]
        if name in self.OVERFLOWS and a == 1 << 63 and b == MASK:
            return [0, 0, self.OVERFLOWS[name]]
        r = expected(a, b)
        if name == "ull_divremi":
            return [r[4], r[5], 0]
        column = {"ull_rshift": 0, "ll_lshift": 1, "ll_rshift": 2, "ll_mul": 3, "ull_div": 4, "ull_rem": 5, "ll_rem": 5,
                  "ll_div": 6, "ll_mod": 7}[name]
        return [r[column], 0, 0]

    @unittest.skipUnless(sys.platform == "linux", "maps memory at the N64's address")
    def test_calls(self):
        compiler = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not compiler:
            self.skipTest("no C compiler")
        names = ["ull_rshift", "ull_rem", "ull_div", "ll_lshift", "ll_rem", "ll_div", "ll_mul", "ull_divremi", "ll_mod",
                 "ll_rshift"]
        values = [0, 1, 7, 33, 0x8000, 0xFFFF, 1 << 32, 1 << 63, MASK, 0x123456789ABCDEF0]
        cases = [(n, a, b) for n in names for a in values for b in values]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "calls"
            (Path(tmp) / "lambo_hle.h").write_text("")  # generated in a real build; it only declares the functions
            subprocess.run([compiler, "-std=gnu11", "-O2", "-fwrapv", "-fno-strict-aliasing", "-w",
                            "-I", tmp, "-I", str(ROOT / "miyoo/hh"), "-I", str(ROOT / "miyoo/hh/recomp"),
                            str(ROOT / "tests/test_miyoo_mips64_calls.c"), "-lm", "-o", str(exe)], check=True)
            run = subprocess.run([str(exe)], input="".join(f"{n} {a:x} {b:x}\n" for n, a, b in cases),
                                 capture_output=True, text=True)
        if run.returncode == 77:
            self.skipTest("0x80100000 is not free")
        self.assertEqual(run.returncode, 0, run.stderr)
        lines = run.stdout.splitlines()
        self.assertEqual(len(lines), len(cases))
        for (n, a, b), line in zip(cases, lines):
            self.assertEqual([int(v, 16) for v in line.split()], self.expected(n, a, b), f"{n} {a:x} {b:x}")


if __name__ == "__main__":
    unittest.main()
