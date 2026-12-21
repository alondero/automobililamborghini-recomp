"""RT64's HDR brightness curve and output shader, run on the CPU.

No ROM or GPU needed. The checks are the promises made in docs/hdr.md: normal
brightness is unchanged, highlights rise smoothly and never pass the peak, and
the HDR10 encoding matches published ST 2084 values. The second test runs the
shader source itself: color primaries, encodings and interface blending.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import ROOT, patched_file

HEADER = "src/shared/rt64_hdr_output.h"
SHADER = "src/shaders/HdrOutputPS.hlsl"
FIXTURE = r"""
#define HLSL_CPU
#include "%s"
#include <cstdio>
#include <initializer_list>
using namespace interop;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED: %%s (line %%d)\n", #c, __LINE__); ++failures; } } while (0)
static bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }
int main() {
    for (float paper : {80.0f, 200.0f, 500.0f}) {
        for (float peak : {400.0f, 1000.0f, 4000.0f}) {
            const float top = std::fmax(paper, peak);
            for (float strength : {0.0f, 0.5f, 1.0f}) {
                float last = 0.0f;
                for (int i = 0; i <= 1000; i++) {
                    const float x = i / 1000.0f;
                    const float nits = hdrLuminanceToNits(x, paper, top, strength);
                    CHECK(nits >= last && nits <= top);
                    if (x <= 0.8f || strength == 0.0f) CHECK(near(nits, x * paper, 0.01f));
                    // No visible step: the slope is bounded by the end of the curve.
                    CHECK(nits - last <= (paper + 10.0f * (top - paper)) / 1000.0f + 0.01f);
                    last = nits;
                }
                CHECK(near(last, paper + strength * (top - paper), 0.05f));
            }
        }
    }
    for (int i = 0; i <= 255; i++) CHECK(near(hdrEncodeGamma(hdrDecodeGamma(i / 255.0f)), i / 255.0f, 0.0005f));
    CHECK(hdrDecodeGamma(-1.0f) == 0.0f);
    // ST 2084 code values for 0, 100, 1000 and 10000 nits.
    CHECK(near(hdrEncodePQ(0.0f), 0.0f, 0.0001f));
    CHECK(near(hdrEncodePQ(100.0f), 0.5081f, 0.0005f));
    CHECK(near(hdrEncodePQ(1000.0f), 0.7518f, 0.0005f));
    CHECK(near(hdrEncodePQ(10000.0f), 1.0f, 0.0001f));
    return failures ? 1 : 0;
}
"""


@unittest.skipUnless((ROOT / "lib/rt64/.git").exists(), "RT64 submodule not initialized")
@unittest.skipUnless(shutil.which("g++"), "g++ needed for the HDR curve fixture")
class HdrOutputCurveTests(unittest.TestCase):
    def compile_run(self, tree, code):
        source = tree / "fixture.cpp"
        source.write_text(code, encoding="utf-8")
        exe = tree / "fixture.exe"
        build = subprocess.run(["g++", "-std=c++17", "-Wall", "-Werror", str(source), "-o", str(exe)],
                               capture_output=True, text=True)
        self.assertEqual(build.returncode, 0, build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
        self.assertEqual(run.returncode, 0, run.stdout)

    def test_curve(self):
        with tempfile.TemporaryDirectory(prefix="lambo-hdr-curve-") as temporary:
            tree = Path(temporary)
            patched_file(ROOT / "lib/rt64", HEADER, tree)
            self.compile_run(tree, FIXTURE % HEADER)

    def test_shader(self):
        with tempfile.TemporaryDirectory(prefix="lambo-hdr-shader-") as temporary:
            tree = Path(temporary)
            patched_file(ROOT / "lib/rt64", HEADER, tree)
            shader = patched_file(ROOT / "lib/rt64", SHADER, tree)
            # Bindings and semantics have no C++ spelling. The code below them is compiled as written.
            shader = re.sub(r"^(#include .*|.*: register\(.*)$", "", shader, flags=re.M)
            shader = shader.replace("in float4 pos : SV_Position, in float2 uv : TEXCOORD0) : SV_TARGET",
                                    "float4 pos, float2)")
            shader = re.sub(r"\.(rgb|xy)\b", r".\1()", shader)
            fixture = (ROOT / "tests/fixtures/hdr_output_shader.cpp").read_text(encoding="utf-8")
            self.compile_run(tree, fixture.replace("// PRODUCTION_SHADER", shader))


if __name__ == "__main__":
    unittest.main()
