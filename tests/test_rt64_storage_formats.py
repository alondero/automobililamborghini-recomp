"""Shaders must declare the format of the textures they write, and share words safely.

DXC declares every RWTexture2D<float4> as Rgba32f. RT64 bound RGBA8 and RGBA16
textures to those declarations, which Vulkan leaves undefined. Drivers that
trust the declaration then corrupt every decoded texture. Patch 0084 declares
the real formats and moves native framebuffer pixels to word buffers.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import ROOT, patched_file

RT64 = ROOT / "lib/rt64"
DXC = RT64 / "src/contrib/dxc"
RGBA32F, R32F, RGBA8, RGBA16, R32UI = 1, 3, 4, 10, 33

# Writes and reads every pixel of an 8-bit, 16-bit and 32-bit image in the order given, as the shaders do.
FIXTURE = r"""
#include <cstdint>
#include <cstdio>
#include <vector>
typedef uint32_t uint;
enum { G_IM_SIZ_4b, G_IM_SIZ_8b, G_IM_SIZ_16b, G_IM_SIZ_32b };
%s
int main() {
    const uint pixels = 320 * 240 + 3;
    for (uint siz : { G_IM_SIZ_8b, G_IM_SIZ_16b, G_IM_SIZ_32b }) {
        const uint bytes = 1 << (siz - 1);
        std::vector<uint> words((pixels * bytes + 3) / 4, 0xA5A5A5A5);
        std::vector<uint8_t> expected((uint8_t *)words.data(), (uint8_t *)(words.data() + words.size()));
        // Leave the first and last pixels alone: a partial update must keep its neighbours.
        for (uint step = 0; step < pixels; step++) {
            const uint i = uint((uint64_t(step) * 7919) %% pixels);
            if (i == 0 || i == pixels - 1) continue;
            const uint value = i * 2654435761u, mask = NativePixelMask(siz), shift = NativePixelShift(i, siz);
            words[NativeWordIndex(i, siz)] &= ~(mask << shift);
            words[NativeWordIndex(i, siz)] |= (value & mask) << shift;
            for (uint b = 0; b < bytes; b++) expected[i * bytes + b] = uint8_t(value >> (8 * b));
        }
        bool same = true, read = true;
        for (size_t b = 0; b < expected.size(); b++) same &= ((uint8_t *)words.data())[b] == expected[b];
        for (uint i = 0; i < pixels; i++) {
            uint value = 0;
            for (uint b = 0; b < bytes; b++) value |= uint(expected[i * bytes + b]) << (8 * b);
            read &= ExtractNativeUINT(words[NativeWordIndex(i, siz)], i, siz) == value;
        }
        std::printf("siz=%%u memory=%%d read=%%d\n", siz, same, read);
    }
}
"""


def storage_formats(spirv):
    """Return the declared format of every storage image and storage texel buffer."""
    words = struct.unpack(f"<{len(spirv) // 4}I", spirv)
    formats, position = [], 5
    while position < len(words):
        if words[position] & 0xFFFF == 25 and words[position + 7] == 2:  # OpTypeImage, Sampled = 2
            formats.append(words[position + 8])
        position += words[position] >> 16
    return sorted(formats)


@unittest.skipUnless((RT64 / ".git").exists(), "RT64 submodule not initialized")
class StorageFormatTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("g++"), "g++ needed for the packing fixture")
    def test_packed_pixels_match_typed_buffer_memory(self):
        with tempfile.TemporaryDirectory(prefix="lambo-storage-") as directory:
            tree = Path(directory)
            common = patched_file(RT64, "src/shaders/FbCommon.hlsli", tree)
            helpers = common[common.index("uint NativePixelBits("):common.index("uint EndianSwapUINT16(")]
            cpp, exe = tree / "fixture.cpp", tree / "fixture.exe"
            cpp.write_text(FIXTURE % helpers, encoding="utf-8")
            build = subprocess.run(["g++", "-std=c++17", str(cpp), "-o", str(exe)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            lines = subprocess.check_output([str(exe)], text=True, timeout=10).splitlines()
        self.assertEqual(lines, [f"siz={siz} memory=1 read=1" for siz in (1, 2, 3)])

    @unittest.skipUnless(sys.platform == "linux" and os.uname().machine == "x86_64" and (DXC / "bin/x64/dxc-linux").is_file(),
                         "the pinned Linux DXC is needed to compile the shaders")
    def test_shaders_declare_the_formats_of_the_bound_textures(self):
        if not (RT64 / "src/shaders/StorageFormat.hlsli").is_file():
            self.skipTest("the dependency patches are not applied to lib/rt64")
        def read(color):
            return sorted([color, R32F, R32UI])

        cases = [
            ("TextureDecodeCS", [], [RGBA8]),
            ("BoxFilterCS", [], [RGBA8]), ("BoxFilterCS", ["HDR_COLOR_STORAGE"], [RGBA16]),
            ("FbReinterpretCS", [], [RGBA8]), ("FbReinterpretCS", ["HDR_COLOR_STORAGE"], [RGBA16]),
            ("FbReadAnyFullCS", [], read(RGBA8)), ("FbReadAnyFullCS", ["HDR_COLOR_STORAGE"], read(RGBA16)),
            ("FbReadAnyChangesCS", [], read(RGBA8)), ("FbReadAnyChangesCS", ["HDR_COLOR_STORAGE"], read(RGBA16)),
            # Typed buffers cannot hold a whole framebuffer on every driver, so none may remain here.
            ("FbWriteColorCS", [], []), ("FbWriteDepthCS", [], []), ("FbWriteDepthCS", ["MULTISAMPLING"], []),
        ]
        with tempfile.TemporaryDirectory(prefix="lambo-storage-") as directory:
            for shader, defines, expected in cases:
                output = Path(directory) / "shader.spv"
                command = [str(DXC / "bin/x64/dxc-linux"), "-spirv", "-fspv-target-env=vulkan1.0", "-fvk-use-dx-layout",
                           "-O0", f"-I{RT64 / 'src'}", "-E", "CSMain", "-T", "cs_6_3"]
                for define in defines:
                    command += ["-D", define]
                command += [str(RT64 / f"src/shaders/{shader}.hlsl"), "-Fo", str(output)]
                subprocess.run(command, check=True, capture_output=True, text=True,
                               env={**os.environ, "LD_LIBRARY_PATH": str(DXC / "lib/x64")})
                self.assertEqual(storage_formats(output.read_bytes()), expected, (shader, defines))

    def test_shader_library_follows_the_colour_format(self):
        with tempfile.TemporaryDirectory(prefix="lambo-storage-") as directory:
            tree = Path(directory)
            library = patched_file(RT64, "src/render/rt64_shader_library.cpp", tree)
            changes = patched_file(RT64, "src/hle/rt64_framebuffer_changes.cpp", tree)
        for shader in ("FbReadAnyChangesCS", "FbReadAnyFullCS", "FbReinterpretCS", "BoxFilterCS"):
            self.assertRegex(library, rf"usesHDR \?\s+device->createShader\(CREATE_SHADER_INPUTS\({shader}HDRBlobDXIL")
        self.assertTrue(re.search(r"booleanTexture = .*RenderFormat::R32_UINT", changes))


if __name__ == "__main__":
    unittest.main()
