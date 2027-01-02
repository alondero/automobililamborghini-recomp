"""A lost graphics device is reported, and the interface does not cause one.

A field crash on Windows wrote through the null pointer of a failed Map, and no
log said why the device was gone. No Windows, ROM or GPU needed: the patched
code is compiled against fakes. That is not a run on Windows.
"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import PLUME, ROOT, method, patched_file, patched_plume_vulkan

FRONTEND = ROOT / "lib/RecompFrontend"


@unittest.skipUnless(shutil.which("g++"), "g++ needed for the device failure fixtures")
class GraphicsDeviceFailureTests(unittest.TestCase):
    def run_fixture(self, tree, name, marker, code):
        fixture = (ROOT / "tests/fixtures" / name).read_text(encoding="utf-8")
        self.assertIn(marker, fixture)
        cpp, exe = tree / name, tree / "fixture.exe"
        cpp.write_text(fixture.replace(marker, code), encoding="utf-8")
        build = subprocess.run(["g++", "-std=c++17", "-UNDEBUG", str(cpp), "-o", str(exe)], capture_output=True, text=True)
        self.assertEqual(build.returncode, 0, build.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
        self.assertEqual(run.returncode, 0, run.stderr)

    @unittest.skipUnless((PLUME / ".git").exists(), "Plume submodule not initialized")
    def test_d3d12_failures_reach_the_host_with_their_reason(self):
        with tempfile.TemporaryDirectory(prefix="lambo-device-failure-") as temporary:
            tree = Path(temporary)
            source = patched_file(PLUME, "plume_d3d12.cpp", tree)
            header = patched_file(PLUME, "plume_render_interface.h", tree)
            code = [method(header, "inline void reportRenderFailure(")]
            code += [method(source, name) for name in (
                "static const char *deviceRemovedReasonName(", "static void reportFailure(",
                "void *D3D12Buffer::map(", "void D3D12CommandQueue::executeCommandLists(",
                "void D3D12CommandQueue::waitForCommandFence(")]
            self.run_fixture(tree, "d3d12_device_failure.cpp", "// PRODUCTION_FAILURES", "\n".join(code))

    @unittest.skipUnless((PLUME / ".git").exists(), "Plume submodule not initialized")
    def test_lost_vulkan_device_reaches_the_host(self):
        with tempfile.TemporaryDirectory(prefix="lambo-device-failure-") as temporary:
            tree = Path(temporary)
            header = patched_file(PLUME, "plume_render_interface.h", tree)
            source = patched_plume_vulkan(tree)
            code = [method(header, "inline void reportRenderFailure("), method(source, "static void reportQueueFailure(")]
            self.run_fixture(tree, "vulkan_device_failure.cpp", "// PRODUCTION_FAILURES", "\n".join(code))
            for call in ("vkQueueSubmit", "vkWaitForFences"):
                self.assertIn(f'reportQueueFailure("{call}", res);', source)

    @unittest.skipUnless((FRONTEND / ".git").exists(), "RecompFrontend submodule not initialized")
    def test_released_interface_texture_outlives_the_recorded_frame(self):
        with tempfile.TemporaryDirectory(prefix="lambo-ui-texture-") as temporary:
            tree = Path(temporary)
            source = patched_file(FRONTEND, "recompui/src/renderer/ui_renderer.cpp", tree)
            self.run_fixture(tree, "ui_texture_lifetime.cpp", "// PRODUCTION_RELEASE", method(source, "void ReleaseTexture("))
            # start() runs once the last command list is done, so nothing uses the textures any more.
            self.assertIn("stale_textures_.clear();", method(source, "void start(plume::RenderCommandList* list"))


if __name__ == "__main__":
    unittest.main()
