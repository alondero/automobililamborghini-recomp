"""Translucent draws must blend correctly on drivers without dual source blending.

RT64 writes coverage to its first output and the blending factor to a second
one. Vulkan drivers without dualSrcBlend, such as those of Arm Mali GPUs, do
not support that second output, so blended draws there were undefined. Patch
0083 gives those drivers one output and moves the factor into its alpha.
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import PLUME, ROOT, method, patched_file, patched_plume_vulkan

RT64 = ROOT / "lib/rt64"
DXC = RT64 / "src/contrib/dxc"

FIXTURE = r"""
#include <cstdio>
#include <iterator>
#include <memory>
#include <vector>
#include "plume_render_interface_types.h"
using namespace plume;

struct Pipeline { RenderBlendDesc blend; };
struct Device {
    RenderDeviceCapabilities capabilities;
    const RenderDeviceCapabilities &getCapabilities() const { return capabilities; }
    std::unique_ptr<Pipeline> createGraphicsPipeline(const RenderGraphicsPipelineDesc &desc) {
        return std::make_unique<Pipeline>(Pipeline { desc.renderTargetBlend[0] });
    }
};
struct RenderTarget { static RenderFormat colorBufferFormat(bool) { return RenderFormat::R8G8B8A8_UNORM; } };
static const RenderInputSlot RasterInputSlots[1] = { RenderInputSlot(0, 16) };
static const RenderInputElement RasterInputElements[1] = { RenderInputElement("POSITION", 0, 0, RenderFormat::R32G32B32A32_FLOAT, 0, 0) };
struct PipelineCreation {
    Device *device = nullptr;
    const RenderPipelineLayout *pipelineLayout = nullptr;
    const RenderShader *vertexShader = nullptr, *pixelShader = nullptr;
    bool alphaBlend = false, culling = false, zCmp = false, zUpd = false, cvgAdd = false, NoN = false;
    bool usesHDR = false, ownerBuffer = false;
    std::vector<RenderSpecConstant> specConstants;
    RenderMultisampling multisampling;
};
struct RasterShader { static std::unique_ptr<Pipeline> createPipeline(const PipelineCreation &c); };
std::unique_ptr<Pipeline> %s

static float factor(RenderBlend blend, const float *source, const float *second) {
    switch (blend) {
    case RenderBlend::ZERO: return 0.0f;
    case RenderBlend::ONE: return 1.0f;
    case RenderBlend::SRC_ALPHA: return source[1];
    case RenderBlend::INV_SRC_ALPHA: return 1.0f - source[1];
    case RenderBlend::SRC1_ALPHA: return second ? second[1] : -99.0f;
    case RenderBlend::INV_SRC1_ALPHA: return second ? 1.0f - second[1] : -99.0f;
    default: return -99.0f;
    }
}

// Blends colour 0.8 at a factor of 0.25 with coverage 0.5 over colour 0.4 with coverage 1.
static void draw(bool dualSource, bool alphaBlend, bool cvgAdd) {
    Device device;
    device.capabilities.dualSourceBlend = dualSource;
    PipelineCreation creation;
    creation.device = &device;
    creation.alphaBlend = alphaBlend;
    creation.cvgAdd = cvgAdd;
    const RenderBlendDesc blend = RasterShader::createPipeline(creation)->blend;
    const float second[2] = { 0.25f, 0.25f };
    const float source[2] = { 0.8f, (alphaBlend && !dualSource) ? 0.25f : 0.5f };
    const float *index1 = dualSource ? second : nullptr;
    float color = source[0], alpha = source[1];
    if (blend.blendEnabled) {
        color = source[0] * factor(blend.srcBlend, source, index1) + 0.4f * factor(blend.dstBlend, source, index1);
        alpha = source[1] * factor(blend.srcBlendAlpha, source, index1) + 1.0f * factor(blend.dstBlendAlpha, source, index1);
    }
    std::printf("dual=%%d blend=%%d add=%%d color=%%.2f coverage=%%.2f\n", dualSource, alphaBlend, cvgAdd, color, alpha);
}

int main() {
    for (bool dualSource : { true, false })
        for (bool alphaBlend : { false, true })
            for (bool cvgAdd : { false, true }) draw(dualSource, alphaBlend, cvgAdd);
}
"""


def output_decorations(spirv):
    """Return the (location, index) of every fragment output in a SPIR-V module."""
    words = struct.unpack(f"<{len(spirv) // 4}I", spirv)
    locations, indices, outputs = {}, {}, []
    position = 5
    while position < len(words):
        count, opcode = words[position] >> 16, words[position] & 0xFFFF
        operands = words[position + 1:position + count]
        if opcode == 71 and operands[1] == 30:  # OpDecorate Location
            locations[operands[0]] = operands[2]
        elif opcode == 71 and operands[1] == 32:  # OpDecorate Index
            indices[operands[0]] = operands[2]
        elif opcode == 59 and operands[2] == 3:  # OpVariable Output
            outputs.append(operands[1])
        position += count
    return sorted((locations[item], indices.get(item, 0)) for item in outputs)


@unittest.skipUnless((PLUME / ".git").exists(), "Plume submodule not initialized")
class SingleSourceBlendTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("g++"), "g++ needed for the blend fixture")
    def test_color_matches_dual_source_and_blended_draws_keep_coverage(self):
        with tempfile.TemporaryDirectory(prefix="lambo-single-source-") as directory:
            tree = Path(directory)
            source = patched_file(RT64, "src/render/rt64_raster_shader.cpp", tree)
            patched_file(PLUME, "plume_render_interface_types.h", tree)
            # The header names X11's window types on Linux; CI has no X11 headers.
            (tree / "X11").mkdir()
            (tree / "X11/Xlib.h").write_text("typedef struct _XDisplay Display;\ntypedef unsigned long Window;\n")
            cpp = tree / "fixture.cpp"
            cpp.write_text(FIXTURE % method(source, "RasterShader::createPipeline("), encoding="utf-8")
            exe = tree / "fixture.exe"
            build = subprocess.run(["g++", "-std=c++17", f"-I{tree}", str(cpp), "-o", str(exe)],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            lines = subprocess.check_output([str(exe)], text=True, timeout=10).splitlines()
        self.assertEqual(lines, [
            "dual=1 blend=0 add=0 color=0.80 coverage=0.50",
            "dual=1 blend=0 add=1 color=0.80 coverage=1.50",
            "dual=1 blend=1 add=0 color=0.50 coverage=0.50",
            "dual=1 blend=1 add=1 color=0.50 coverage=1.50",
            "dual=0 blend=0 add=0 color=0.80 coverage=0.50",
            "dual=0 blend=0 add=1 color=0.80 coverage=1.50",
            "dual=0 blend=1 add=0 color=0.50 coverage=1.00",
            "dual=0 blend=1 add=1 color=0.50 coverage=1.00",
        ])

    @unittest.skipUnless(sys.platform == "linux" and os.uname().machine == "x86_64" and (DXC / "bin/x64/dxc-linux").is_file(),
                         "the pinned Linux DXC is needed to compile the shaders")
    def test_single_source_shaders_declare_one_output(self):
        # The shaders come from the patched tree, because they include most of RT64's headers.
        if "SINGLE_SOURCE_BLEND" not in (RT64 / "src/shaders/RasterPS.hlsl").read_text(encoding="utf-8"):
            self.skipTest("the dependency patches are not applied to lib/rt64")
        with tempfile.TemporaryDirectory(prefix="lambo-single-source-") as directory:
            for params in ("DYNAMIC_RENDER_PARAMS", "SPEC_CONSTANT_RENDER_PARAMS"):
                for defines, expected in (([], [(0, 0), (0, 1)]), (["SINGLE_SOURCE_BLEND"], [(0, 0)])):
                    output = Path(directory) / "shader.spv"
                    command = [str(DXC / "bin/x64/dxc-linux"), "-spirv", "-fspv-target-env=vulkan1.0",
                               "-fvk-use-dx-layout", f"-I{RT64 / 'src'}", "-E", "PSMain", "-T", "ps_6_3", "-D", params]
                    for define in defines:
                        command += ["-D", define]
                    command += [str(RT64 / "src/shaders/RasterPS.hlsl"), "-Fo", str(output)]
                    subprocess.run(command, check=True, capture_output=True, text=True,
                                   env={**os.environ, "LD_LIBRARY_PATH": str(DXC / "lib/x64")})
                    self.assertEqual(output_decorations(output.read_bytes()), expected, (params, defines))

    def test_vulkan_reports_the_driver_features_instead_of_assuming_them(self):
        with tempfile.TemporaryDirectory(prefix="lambo-single-source-") as directory:
            source = patched_plume_vulkan(Path(directory))
        self.assertIn("capabilities.dualSourceBlend = deviceFeatures.features.dualSrcBlend;", source)
        self.assertIn("rasterization.depthClampEnable = !desc.depthClipEnabled && device->capabilities.depthClamp;", source)


if __name__ == "__main__":
    unittest.main()
