"""RT64's headlights and hall lamps without a GPU (docs/jp-weather.md#night-rendering).

The lamp functions of the patched shaders run on the CPU, also with lamps that make no
sense, and the shaders that use them compile for Vulkan and Direct3D 12.
"""
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import ROOT, method, patched_rt64_shaders

DXC = ROOT / "lib/rt64/src/contrib/dxc"


@unittest.skipUnless((ROOT / "lib/rt64/.git").exists(), "RT64 submodule not initialized")
class SceneSpotlightTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="lambo-spot-")
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.tree = Path(cls.temporary.name)
        cls.source = patched_rt64_shaders(cls.tree)

    def shader(self, name):
        return (self.source / "shaders" / name).read_text(encoding="utf-8")

    def test_every_loop_over_the_lamps_is_bounded(self):
        for name in ("RasterPS.hlsl", "SunShadowReceiverPS.hlsl"):
            with self.subTest(shader=name):
                text = self.shader(name)
                self.assertEqual((text.count("FbParams.spot.count"), text.count("i<SpotLightCount()")), (0, 1))

    @unittest.skipUnless(shutil.which("g++"), "g++ needed for the lamp fixture")
    def test_lamp_functions(self):
        common, receiver = self.shader("FbRendererCommon.hlsli"), self.shader("SunShadowReceiverPS.hlsl")
        code = "\n".join("static " + method(source, signature) for source, signature in (
            (common, "uint SpotLightCount()"), (common, "float SpotContribution(uint i, float3 position)"),
            (receiver, "float3 WithSunShadow(float3 lamps, float transmission, float fog)")))
        fixture = (ROOT / "tests/fixtures/scene_spotlights_shader.cpp").read_text(encoding="utf-8")
        source, exe = self.tree / "fixture.cpp", self.tree / "fixture.exe"
        source.write_text(fixture.replace("// PRODUCTION_SHADER", code), encoding="utf-8")
        build = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Werror", str(source), "-o", str(exe)],
                               capture_output=True, text=True, timeout=60)
        self.assertEqual(build.returncode, 0, build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
        self.assertEqual(run.returncode, 0, run.stdout)

    @unittest.skipUnless(sys.platform.startswith("linux") and platform.machine() == "x86_64",
                         "uses the pinned Linux shader compiler")
    def test_shaders_compile(self):
        compiler = DXC / "bin/x64/dxc-linux"
        if not compiler.exists():
            self.skipTest("shader compiler not checked out")
        environment = dict(os.environ, LD_LIBRARY_PATH=str(DXC / "lib/x64"))
        output = self.tree / "shader.bin"
        for name, defines in (("SunShadowReceiverPS", ()), ("SunShadowReceiverPS", ("MULTISAMPLING",)),
                              ("SunShadowCompositePS", ()), ("SunShadowCompositePS", ("MULTISAMPLING",))):
            for target in (("-spirv", "-fspv-target-env=vulkan1.2"), ()):
                with self.subTest(shader=name, defines=defines, spirv=bool(target)):
                    output.unlink(missing_ok=True)
                    run = subprocess.run(
                        [str(compiler), *target, "-T", "ps_6_5", "-E", "PSMain", "-I", str(self.source),
                         *[f"-D{define}" for define in defines], "-Fo", str(output),
                         str(self.source / f"shaders/{name}.hlsl")],
                        env=environment, capture_output=True, text=True, timeout=60)
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertGreater(output.stat().st_size, 0)


if __name__ == "__main__":
    unittest.main()
