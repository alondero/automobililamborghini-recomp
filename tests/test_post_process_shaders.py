"""RT64's scene effects without a GPU (docs/post-processing.md).

The shaders compile for Vulkan and Direct3D 12, and the tone curves run on the CPU: they
rise steadily, keep black and white, and never leave the range of a display.
"""
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import ROOT, method, patched_rt64_shaders

VARIANTS = [
    ("ScenePostCapturePS", ()), ("ScenePostCapturePS", ("MULTISAMPLING",)),
    ("ScenePostBloomPS", ("PREFILTER",)), ("ScenePostBloomPS", ("DOWNSAMPLE",)),
    ("ScenePostBloomPS", ("UPSAMPLE",)), ("ScenePostPS", ()),
    ("SurfaceReflectionPS", ()), ("SurfaceReflectionVS", ()),
]
DXC = ROOT / "lib/rt64/src/contrib/dxc"


@unittest.skipUnless((ROOT / "lib/rt64/.git").exists(), "RT64 submodule not initialized")
class PostProcessShaderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="lambo-post-")
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.tree = Path(cls.temporary.name)
        cls.source = patched_rt64_shaders(cls.tree)

    def test_build_lists_every_variant(self):
        patch = "".join((ROOT / f"patches/{name}.patch").read_text(encoding="utf-8")
                        for name in ("0095-rt64-scene-post-processing", "0096-rt64-surface-reflections"))
        for name, defines in VARIANTS:
            line = next((line for line in patch.splitlines() if line.startswith(("+build_pixel_shader(", "+build_vertex_shader("))
                         and f'/{name}.hlsl"' in line and all(f"-D {define}" in line for define in defines)
                         and (defines or "-D" not in line)), None)
            self.assertIsNotNone(line, f"{name} {defines} is not built")

    @unittest.skipUnless(sys.platform.startswith("linux") and platform.machine() == "x86_64",
                         "uses the pinned Linux shader compiler")
    def test_shaders_compile(self):
        compiler = DXC / "bin/x64/dxc-linux"
        if not compiler.exists():
            self.skipTest("shader compiler not checked out")
        environment = dict(os.environ, LD_LIBRARY_PATH=str(DXC / "lib/x64"))
        output = self.tree / "shader.bin"
        for name, defines in VARIANTS:
            stage = name[-2:]
            for target in (("-spirv",), ()):
                with self.subTest(shader=name, defines=defines, spirv=bool(target)):
                    output.unlink(missing_ok=True)
                    run = subprocess.run(
                        [str(compiler), *target, "-T", f"{stage.lower()}_6_0", "-E", f"{stage}Main", "-I", str(self.source),
                         *[f"-D{define}" for define in defines], "-Fo", str(output),
                         str(self.source / f"shaders/{name}.hlsl")],
                        env=environment, capture_output=True, text=True, timeout=60)
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertGreater(output.stat().st_size, 0)

    @unittest.skipUnless(shutil.which("g++"), "g++ needed for the curve fixture")
    def test_curves(self):
        shader = (self.source / "shaders/ScenePostPS.hlsl").read_text(encoding="utf-8")
        code = "\n".join("static " + method(shader, f"float3 {name}(float3 color)") for name in ("Filmic", "Vibrant"))
        code = re.sub(r"\bluminance\.xxx\b", "grey(luminance)", code)
        fixture = (ROOT / "tests/fixtures/scene_post_shader.cpp").read_text(encoding="utf-8")
        source, exe = self.tree / "fixture.cpp", self.tree / "fixture.exe"
        source.write_text(fixture.replace("// PRODUCTION_SHADER", code), encoding="utf-8")
        build = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Werror", str(source), "-o", str(exe)],
                               capture_output=True, text=True, timeout=60)
        self.assertEqual(build.returncode, 0, build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
        self.assertEqual(run.returncode, 0, run.stdout)


if __name__ == "__main__":
    unittest.main()
