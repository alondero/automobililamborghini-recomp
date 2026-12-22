"""libultra's 64-bit helpers in C (miyoo/hh/hh_mips64.h) against Python's integers."""
from pathlib import Path
import random
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MASK = (1 << 64) - 1


def signed(v):
    return v - (1 << 64) if v >> 63 else v


def expected(a, b):
    sa, sb, n = signed(a), signed(b), b & 63
    out = [a >> n, a << n, sa >> n, a * b, a // b if b else 0, a % b if b else 0]
    if b and not (sa == -(1 << 63) and sb == -1):
        quotient = abs(sa) // abs(sb)  # C truncates; the ROM's ll_mod has the divisor's sign, as Python's % does
        out += [quotient if (sa < 0) == (sb < 0) else -quotient, sa % sb]
    else:
        out += [0, 0]
    return [v & MASK for v in out]


class Mips64Tests(unittest.TestCase):
    def test_helpers_match_integer_arithmetic(self):
        compiler = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not compiler:
            self.skipTest("no C compiler")
        edge = [0, 1, 2, 7, 31, 32, 33, 63, 64, 0xFFFFFFFF, 1 << 32, (1 << 63) - 1, 1 << 63, MASK, MASK - 6]
        rng = random.Random(64)
        cases = [(a, b) for a in edge for b in edge]
        cases += [(rng.getrandbits(rng.randint(1, 64)), rng.getrandbits(rng.randint(1, 64))) for _ in range(4000)]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "mips64"
            subprocess.run([compiler, "-O2", "-fwrapv", "-I", str(ROOT / "miyoo/hh"),
                            str(ROOT / "tests/test_miyoo_mips64.c"), "-o", str(exe)], check=True)
            text = "".join(f"{a:x} {b:x}\n" for a, b in cases)
            lines = subprocess.run([str(exe)], input=text, capture_output=True, text=True, check=True).stdout.splitlines()
        self.assertEqual(len(lines), len(cases))
        for (a, b), line in zip(cases, lines):
            self.assertEqual([int(v, 16) for v in line.split()], expected(a, b), f"{a:x} {b:x}")


if __name__ == "__main__":
    unittest.main()
