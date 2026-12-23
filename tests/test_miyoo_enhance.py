"""The Miyoo build's race field and draw distance against the desktop's, and the wiring of its options."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HH = ROOT / "miyoo/hh"
GCC = shutil.which("gcc") if sys.platform.startswith("linux") and sys.maxsize > 2**32 else None
GXX = shutil.which("g++") if GCC else None

# What the desktop's two sources use of headers that need submodules, which the Miyoo CI job does not check out
DESKTOP_SOURCES = ("lambo_race_field.cpp", "lambo_no_lod.cpp", "lambo_no_lod_policy.cpp")
DESKTOP_HEADERS = ("lambo_race_field.h", "lambo_vehicle.h", "lambo_no_lod_policy.h")
DESKTOP_CONFIG_H = """#pragma once
namespace lambo::config {
int race_cars();
bool no_lod();
bool no_lod_circuit(int circuit);
double draw_distance(int circuit);
}
"""
DESKTOP_RECOMP_H = """#pragma once
#include <stddef.h>
#include <stdint.h>
typedef uint64_t gpr;
#define LAMBO_AT(reg, offset) ((uint32_t)((reg) + (offset)) - 0x80000000u)
#define MEM_W(offset, reg) (*(int32_t*)(rdram + LAMBO_AT(reg, offset)))
#define MEM_H(offset, reg) (*(int16_t*)(rdram + (LAMBO_AT(reg, offset) ^ 2)))
#define MEM_B(offset, reg) (*(int8_t*)(rdram + (LAMBO_AT(reg, offset) ^ 3)))
"""


def text(path):
    return (ROOT / path).read_text(encoding="utf-8")


@unittest.skipUnless(GCC and GXX, "needs gcc and g++ on 64-bit Linux")
class HostTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.dir = Path(directory.name)

    def run_ok(self, *command):
        done = subprocess.run([str(part) for part in command], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)

    def test_race_field_and_draw_distance_match_the_desktop(self):
        (self.dir / "recomp.h").write_text(DESKTOP_RECOMP_H, encoding="utf-8")
        (self.dir / "lambo_config.h").write_text(DESKTOP_CONFIG_H, encoding="utf-8")
        for name in DESKTOP_SOURCES + DESKTOP_HEADERS:
            shutil.copy(ROOT / "src" / name, self.dir / name)
        objects = []
        for name in ("hh_racefield", "hh_drawdist"):
            objects.append(self.dir / f"{name}.o")
            self.run_ok(GCC, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-c", HH / f"{name}.c", "-o", objects[-1])
        self.run_ok(GXX, "-std=c++20", "-O1", "-fno-strict-aliasing", "-w", "-I", self.dir, "-I", HH,
                    ROOT / "tests/test_miyoo_enhance.cpp", *(self.dir / name for name in DESKTOP_SOURCES), *objects, "-o", self.dir / "compare")
        self.run_ok(self.dir / "compare")


class WiringTests(unittest.TestCase):
    def test_every_guest_call_is_answered_once(self):
        declared = set(re.findall(r"\bvoid (lambo_\w+)\(uint8_t", text("src/lambo_guest_calls.h")))
        answered = re.findall(r"^(?:SEAM|UNUSED_SEAM|ANSWER|SAME_FLOAT)\((lambo_\w+)", text("miyoo/hh/hh_enhance.c"), re.M)
        self.assertGreater(len(declared), 40)
        self.assertEqual(sorted(answered), sorted(declared))

    def test_every_option_defaults_to_the_original_game(self):
        options = text("miyoo/hh/hh_options.c")
        rows = dict(re.findall(r'\.key = "(\w+)".*?\.def = "([^"]+)"', options, re.S))
        self.assertEqual(rows, {"fps60": "0", "draw_distance": "1", "race_cars": "6"})
        sources = text("miyoo/hh/hh_enhance.c")
        for key in rows:
            self.assertIn(f'getenv("LAMBO_{key.upper()}")', sources)


if __name__ == "__main__":
    unittest.main()
