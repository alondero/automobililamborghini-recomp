"""A Vulkan driver that rejects a pipeline must stop renderer setup, not crash.

Issue 367: the Adreno 750 system driver returned VK_ERROR_UNKNOWN from
vkCreateComputePipelines. Plume still returned a wrapper around a null handle,
RT64 finished setup, and the first frame bound the null pipeline.
"""

import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import PLUME, ROOT, method, patched_file, patched_plume_vulkan

RT64 = ROOT / "lib/rt64"

PLUME_FIXTURE = r"""
#include <cstdio>
#include <memory>

struct RenderPipeline { virtual ~RenderPipeline() = default; };
struct RenderComputePipelineDesc { bool driverAccepts; };
struct RenderGraphicsPipelineDesc { bool driverAccepts; };
using VkPipeline = void *;
#define VK_NULL_HANDLE nullptr
static int nativePipeline;

struct VulkanDevice;
struct VulkanComputePipeline : RenderPipeline {
    VkPipeline vk = VK_NULL_HANDLE;
    VulkanComputePipeline(VulkanDevice *, const RenderComputePipelineDesc &desc) {
        if (desc.driverAccepts) vk = &nativePipeline;
    }
};
struct VulkanGraphicsPipeline : RenderPipeline {
    VkPipeline vk = VK_NULL_HANDLE;
    VulkanGraphicsPipeline(VulkanDevice *, const RenderGraphicsPipelineDesc &desc) {
        if (desc.driverAccepts) vk = &nativePipeline;
    }
};
struct VulkanDevice {
    std::unique_ptr<RenderPipeline> createComputePipeline(const RenderComputePipelineDesc &desc);
    std::unique_ptr<RenderPipeline> createGraphicsPipeline(const RenderGraphicsPipelineDesc &desc);
};

%s

int main() {
    VulkanDevice device;
    std::printf("compute accepted=%%d rejected=%%d\n",
                device.createComputePipeline({true}) != nullptr,
                device.createComputePipeline({false}) != nullptr);
    std::printf("graphics accepted=%%d rejected=%%d\n",
                device.createGraphicsPipeline({true}) != nullptr,
                device.createGraphicsPipeline({false}) != nullptr);
}
"""

LIBRARY_FIXTURE = r"""
#include <cstdio>
#include <memory>
#include <vector>

struct RenderPipeline {};
struct RenderPipelineLayout {};
struct ShaderRecord {
    std::unique_ptr<RenderPipeline> pipeline;
    std::unique_ptr<RenderPipelineLayout> pipelineLayout;
};
namespace RT64 {
struct ShaderLibrary {
    ShaderRecord idle, rspProcess, fbWriteDepthMS, rtCopyColorToDepthMS;
    std::vector<const char *> rejectedCommonPipelines;
    std::vector<const char *> rejectedMultisamplingPipelines;
    void notePipeline(std::vector<const char *> &rejected, const char *name, const ShaderRecord &record);
    std::vector<const char *> rejectedPipelineNames() const;
};
%s
}

int main() {
    RT64::ShaderLibrary library;
    // Issue 367 on the SM-T720: with antialiasing off RT64 builds this layout
    // and never asks the driver for the pipeline. That is not a rejection.
    library.rtCopyColorToDepthMS.pipelineLayout = std::make_unique<RenderPipelineLayout>();

    library.idle.pipeline = std::make_unique<RenderPipeline>();
    library.notePipeline(library.rejectedCommonPipelines, "idle", library.idle);
    library.notePipeline(library.rejectedCommonPipelines, "rspProcess", library.rspProcess);
    library.notePipeline(library.rejectedMultisamplingPipelines, "fbWriteDepthMS", library.fbWriteDepthMS);
    for (const char *name : library.rejectedPipelineNames()) std::printf("%%s\n", name);
}
"""


def run_fixture(tree, text):
    cpp = tree / "fixture.cpp"
    cpp.write_text(text, encoding="utf-8")
    exe = tree / "fixture.exe"
    build = subprocess.run(["g++", "-std=c++17", str(cpp), "-o", str(exe)], capture_output=True, text=True)
    if build.returncode:
        raise AssertionError(build.stderr)
    return subprocess.check_output([str(exe)], text=True, timeout=10).splitlines()


@unittest.skipUnless((PLUME / ".git").exists(), "Plume submodule not initialized")
@unittest.skipUnless(shutil.which("g++"), "g++ needed for the pipeline failure fixtures")
class VulkanPipelineFailureTests(unittest.TestCase):
    def test_plume_returns_no_pipeline_when_the_driver_rejects_it(self):
        with tempfile.TemporaryDirectory(prefix="lambo-vulkan-pipeline-") as directory:
            tree = Path(directory)
            source = patched_plume_vulkan(tree)
            factories = "\n".join(method(source, f"VulkanDevice::create{kind}Pipeline(")
                                  for kind in ("Compute", "Graphics"))
            factories = factories.replace("VulkanDevice::create", "std::unique_ptr<RenderPipeline> VulkanDevice::create")
            self.assertEqual(run_fixture(tree, PLUME_FIXTURE % factories), [
                "compute accepted=1 rejected=0",
                "graphics accepted=1 rejected=0",
            ])

    def test_shader_library_names_only_the_rejected_pipelines(self):
        with tempfile.TemporaryDirectory(prefix="lambo-rt64-pipelines-") as directory:
            tree = Path(directory)
            source = patched_file(RT64, "src/render/rt64_shader_library.cpp", tree)
            self.assertIn("ShaderLibrary::notePipeline(", source,
                          "the shader library must record a rejection where the pipeline is created")
            methods = "\n".join(kind + method(source, f"ShaderLibrary::{name}(") for kind, name in (
                ("void ", "notePipeline"), ("std::vector<const char *> ", "rejectedPipelineNames")))
            self.assertEqual(run_fixture(tree, LIBRARY_FIXTURE % methods), ["rspProcess", "fbWriteDepthMS"])

    def test_every_pipeline_the_library_creates_is_checked(self):
        with tempfile.TemporaryDirectory(prefix="lambo-rt64-pipelines-") as directory:
            source = patched_file(RT64, "src/render/rt64_shader_library.cpp", Path(directory))
            created = re.finditer(
                r"(\w+)\.pipeline\s*=\s*device->create\w+Pipeline\s*\(", source)
            names = [match.group(1) for match in created]
            self.assertGreaterEqual(len(names), 36)
            assignments = list(re.finditer(
                r"\b\w+\.pipeline\s*=", source))
            for position, match in enumerate(re.finditer(
                    r"(\w+)\.pipeline\s*=\s*device->create\w+Pipeline\s*\(", source)):
                name = match.group(1)
                next_assignment = next((entry.start() for entry in assignments
                                        if entry.start() > match.start()), len(source))
                segment = source[match.end():next_assignment]
                with self.subTest(pipeline=name):
                    self.assertRegex(
                        segment,
                        rf'notePipeline\s*\(\s*rejected\w+Pipelines\s*,\s*"{name}"\s*,\s*{name}\s*\)\s*;')
            for function, rejected in (("setupCommonShaders", "rejectedCommonPipelines"),
                                       ("setupMultisamplingShaders", "rejectedMultisamplingPipelines")):
                body = method(source, f"void ShaderLibrary::{function}(")
                # Antialiasing changes rerun the multisampling setup.
                self.assertIn(f"{rejected}.clear();", body)
                other = ({"rejectedCommonPipelines", "rejectedMultisamplingPipelines"} - {rejected}).pop()
                self.assertNotIn(other, body)

    def test_setup_stops_before_any_frame_can_bind_a_rejected_pipeline(self):
        with tempfile.TemporaryDirectory(prefix="lambo-rt64-setup-") as directory:
            source = patched_file(RT64, "src/hle/rt64_application.cpp", Path(directory))
            setup = method(source, "Application::SetupResult Application::setup(")
            created = setup.index("shaderLibrary->setupMultisamplingShaders(")
            self.assertIn("SetupResult::GraphicsPipelinesRejected", setup)
            rejected = setup.index("SetupResult::GraphicsPipelinesRejected")
            self.assertLess(setup.index("rejectedPipelineNames()", created), rejected)
            # The queues that record frames are created after the shader library.
            self.assertLess(rejected, setup.index("workloadQueue = "))


if __name__ == "__main__":
    unittest.main()
