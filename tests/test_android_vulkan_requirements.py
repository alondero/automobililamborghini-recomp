"""Android Vulkan requirement regression: system drivers without descriptor indexing.

Background: the Android startup check in patch 0013 rejected every driver without
descriptor indexing, so devices on older Adreno system drivers (Vulkan 1.1 without
VK_EXT_descriptor_indexing) needed a Turnip import. RT64 only needed that feature for
its variable-size texture table; patch 0033 gives those drivers a fixed-size table.
The startup check must keep rejecting drivers without scalar block layout, which the
shaders still require. The compiled fixture extracts the added Android check and
runs it against capability records. Series order is enforced by patch replay tests.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCHES = ROOT / "patches"
APPLICATION = "src/hle/rt64_application.cpp"

FIXTURE = r"""
#include <cassert>
#include <cstdio>
namespace RT64 {
enum class SetupResult { Ok, GraphicsDeviceNotFound };
struct Capabilities {
    bool scalarBlockLayout = false;
    bool descriptorIndexing = false;
};
struct Device {
    Capabilities capabilities;
    const Capabilities& getCapabilities() const { return capabilities; }
};
SetupResult check_device(Device* device) {
    // INJECTED_CHECK
    return SetupResult::Ok;
}
} // namespace RT64
int main() {
    using namespace RT64;
    Device device;
    device.capabilities.scalarBlockLayout = false;
    device.capabilities.descriptorIndexing = true;
    assert(check_device(&device) == SetupResult::GraphicsDeviceNotFound);
    device.capabilities.scalarBlockLayout = true;
    device.capabilities.descriptorIndexing = false;
    assert(check_device(&device) == SetupResult::Ok);
    return 0;
}
"""


def added_lines_for(patch, path):
    marker = f"+++ b/{path}\n"
    if marker not in patch:
        return []
    body = patch.split(marker, 1)[1]
    body = re.split(r"^diff --git ", body, maxsplit=1, flags=re.MULTILINE)[0]
    return [line[1:] for line in body.splitlines()
            if line.startswith("+") and not line.startswith("+++")]


def capability_check(lines):
    index = next(index for index, line in enumerate(lines)
                 if "getCapabilities()" in line and "if" in line)
    start = next(index for index in range(index, -1, -1)
                 if lines[index].lstrip().startswith("#if"))
    end = next(index for index in range(index, len(lines))
               if lines[index].lstrip().startswith("#endif"))
    return "\n".join(lines[start:end + 1])


class AndroidStartupCheckTests(unittest.TestCase):
    def setUp(self):
        (self.android_patch,) = PATCHES.glob("0013-*.patch")
        self.lines = added_lines_for(
            self.android_patch.read_text(encoding="utf-8"), APPLICATION)

    @unittest.skipUnless(shutil.which("g++"), "g++ needed for startup check fixture")
    def test_scalar_block_layout_is_required_and_descriptor_indexing_is_not(self):
        block = capability_check(self.lines)
        fixture = FIXTURE.replace("    // INJECTED_CHECK", "\n".join(
            "    " + line for line in block.splitlines()))
        with tempfile.TemporaryDirectory(prefix="lambo-vulkan-req-") as temporary:
            tree = Path(temporary)
            cpp = tree / "check.cpp"
            exe = tree / "check.exe"
            cpp.write_text(fixture, encoding="utf-8")
            build = subprocess.run(
                ["g++", "-std=c++17", "-D__ANDROID__", "-Wall", "-Wextra",
                 str(cpp), "-o", str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
