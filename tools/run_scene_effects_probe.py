"""Build and run the ROM-free GPU checks of RT64's scene effects (docs/post-processing.md, docs/car-reflections.md).

    python tools/run_scene_effects_probe.py

Compiles the production pass and its shaders with the pinned shader compiler and draws
test pictures on every Vulkan device, Mesa's software driver included. Install the
Khronos validation layer (vulkan-validationlayers) to check the Vulkan calls too.
Linux only. The Direct3D 12 path has no probe.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tests.patched_source import PLUME, patched_file, patched_rt64_shaders  # noqa: E402

# probe: (its source, the RT64 sources that it runs, (shader, entry, defines, blob name))
PROBES = {
    "scene-post": ("scene_post_probe.cpp", ("rt64_scene_post_pass",), [
        ("FullScreenVS", "VSMain", (), "FullScreenVS"),
        ("ScenePostCapturePS", "PSMain", (), "ScenePostCapturePS"),
        ("ScenePostCapturePS", "PSMain", ("MULTISAMPLING",), "ScenePostCapturePSMS"),
        ("ScenePostBloomPS", "PSMain", ("PREFILTER",), "ScenePostBloomPrefilterPS"),
        ("ScenePostBloomPS", "PSMain", ("DOWNSAMPLE",), "ScenePostBloomDownPS"),
        ("ScenePostBloomPS", "PSMain", ("UPSAMPLE",), "ScenePostBloomUpPS"),
        ("ScenePostPS", "PSMain", (), "ScenePostPS"),
    ]),
    "surface-reflection": ("surface_reflection_probe.cpp", ("rt64_surface_reflection_pass",), [
        ("SurfaceReflectionVS", "VSMain", (), "SurfaceReflectionVS"),
        ("SurfaceReflectionPS", "PSMain", (), "SurfaceReflectionPS"),
    ]),
}


def compile_shader(source, name, entry, defines, blob, output):
    dxc = ROOT / "lib/rt64/src/contrib/dxc"
    binary = output / f"{blob}.spv"
    subprocess.run([str(dxc / "bin/x64/dxc-linux"), "-spirv", "-T", f"{entry[:2].lower()}_6_0", "-E", entry,
                    *(["-fvk-invert-y"] if entry == "VSMain" else []), "-I", str(source), *[f"-D{define}" for define in defines], "-Fo", str(binary),
                    str(source / f"shaders/{name}.hlsl")],
                   check=True, env=dict(os.environ, LD_LIBRARY_PATH=str(dxc / "lib/x64")))
    data = ",".join(map(str, binary.read_bytes()))
    header = output / f"shaders/{blob}.hlsl.spirv.h"
    header.parent.mkdir(exist_ok=True)
    header.write_text(f"alignas(4) static const unsigned char {blob}BlobSPIRV[] = {{{data}}};\n", encoding="utf-8")


def run_probe(name, output):
    probe, passes, shaders = PROBES[name]
    with tempfile.TemporaryDirectory(prefix="lambo-effects-") as temporary:
        tree = Path(temporary)
        source = patched_rt64_shaders(tree)
        for file in ("plume_vulkan.cpp", "plume_vulkan.h", "plume_render_interface.h",
                     "plume_render_interface_types.h", "plume_render_interface_builders.h"):
            (output / file).write_bytes(patched_file(PLUME, file, tree).encode("utf-8"))
        for file in ["common/rt64_plume.h", *[f"render/{name}{kind}" for name in passes for kind in (".h", ".cpp")]]:
            patched_file(ROOT / "lib/rt64", f"src/{file}", tree)
        for shader in shaders:
            compile_shader(source, *shader, output)
        executable = output / name
        includes = [output, source, PLUME, PLUME / "contrib/volk", PLUME / "contrib/Vulkan-Headers/include",
                    PLUME / "contrib/VulkanMemoryAllocator/include"]
        plume = output / "plume_vulkan.o"
        flags = ["-std=c++17", "-O1", "-g", "-pthread", "-DHLSL_CPU", *[f"-I{path}" for path in includes]]
        compiler = os.environ.get("CXX", "g++")
        subprocess.run([compiler, "-c", str(output / "plume_vulkan.cpp"), "-w", *flags, "-o", str(plume)], check=True)
        subprocess.run([compiler, str(ROOT / "tests/gpu" / probe),
                        *[str(source / f"render/{name}.cpp") for name in passes], str(plume), *flags,
                        "-ldl", "-lX11", "-o", str(executable)], check=True)
    return subprocess.run([str(executable)]).returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("probe", nargs="*", choices=[*PROBES, []], help="Which probes; all without one")
    args = parser.parse_args()
    if not sys.platform.startswith("linux"):
        parser.error("the probes need Linux")
    status = 0
    for name in args.probe or PROBES:
        output = ROOT / "build-scene-effects" / name
        output.mkdir(parents=True, exist_ok=True)
        print(f"== {name}", flush=True)
        status = run_probe(name, output) or status
    return status


if __name__ == "__main__":
    raise SystemExit(main())
