"""Plume's D3D12 swap chain never misreports its format or color space.

No Windows, ROM or GPU needed. The patched resize code is compiled against a
fake DXGI chain that fails at each step. This checks state handling only; it is
not a substitute for running on Windows.
"""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import PLUME, ROOT, method, patched_file

METHODS = (
    "bool D3D12SwapChain::resize()",
    "bool D3D12SwapChain::resizeBuffers(",
    "bool D3D12SwapChain::needsResize()",
    "bool D3D12SwapChain::isEmpty()",
    "void D3D12SwapChain::setTextures()",
)


@unittest.skipUnless((PLUME / ".git").exists(), "Plume submodule not initialized")
@unittest.skipUnless(shutil.which("g++"), "g++ needed for the D3D12 swap chain fixture")
class D3D12SwapChainHdrTests(unittest.TestCase):
    def test_state_follows_dxgi_through_every_failure(self):
        with tempfile.TemporaryDirectory(prefix="lambo-d3d12-hdr-") as temporary:
            tree = Path(temporary)
            source = patched_file(PLUME, "plume_d3d12.cpp", tree)
            fixture = (ROOT / "tests/fixtures/d3d12_swapchain_hdr.cpp").read_text(encoding="utf-8")
            cpp = tree / "fixture.cpp"
            cpp.write_text(fixture.replace("// PRODUCTION_SWAP_CHAIN", "\n".join(method(source, name) for name in METHODS)),
                           encoding="utf-8")
            exe = tree / "fixture.exe"
            build = subprocess.run(["g++", "-std=c++17", "-UNDEBUG", str(cpp), "-o", str(exe)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stderr)


if __name__ == "__main__":
    unittest.main()
