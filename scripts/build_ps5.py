#!/usr/bin/env python3
"""Build a PS5 title into dist/.

    python scripts/build_ps5.py                 # the game, dist/PPSA91300
    python scripts/build_ps5.py --console-test  # the console test, dist/PPSA91301
    python scripts/build_ps5.py --hd-textures textures  # the game with the HD pack

The game needs your USA ROM at the repository root, as every build does. The
script fetches pinned revisions of the PS5 payload SDK, the Vulkan driver (Mesa
RADV), SDL and FreeType into build-ps5/, so the first run takes several
minutes. See docs/PS5.md for what it needs.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.build_android import DEPS as ANDROID_DEPS  # noqa: E402
from scripts.stage_release_notices import stage as stage_release_notices  # noqa: E402
from tools.apply_patches import apply_platform  # noqa: E402

WORK = ROOT / "build-ps5"
SOURCES = WORK / "deps"
# PS5_Vulkan finds the other two PS5 repositories beside itself by these names.
DEPS = {
    "SDL": ANDROID_DEPS["SDL"],
    "freetype": ANDROID_DEPS["freetype"],
    "PS5_Vulkan": ("https://github.com/mihawk-99/PS5_Vulkan.git", "7f492b4c6f67a4e8c8c67a4272cfeef22abea9cc"),
    "PS5_PayloadSDK": ("https://github.com/mihawk-99/PS5_PayloadSDK.git", "611893fc25ef3e138f5bc2c90d829d8b58174cd2"),
    "PS5_Mesa": ("https://github.com/mihawk-99/PS5_Mesa.git", "1ba9874f478657ccf6da72ce55f0260164cc0bd0"),
}
# PS5_Vulkan builds the driver with this older SDK revision. A program needs the
# newer one above: the older one lacks readlink and mkstemp, which the driver
# calls, and reads "0.5" as 0. The author's own titles use the same pair.
DRIVER_SDK_REVISION = "b83202be73e930050e00de0f1b4d9ec46c0391bf"
VULKAN = SOURCES / "PS5_Vulkan"
SDK = WORK / "sdk/ps5-payload-sdk"
RADV = VULKAN / ".deps/native/radv-release/lib/libvulkan_radeon.ps5.a"
NATIVE_TOOL = VULKAN / "build/runtime-shim/ps5-native-tool"
PLUME = ROOT / "lib/rt64/src/contrib/plume"

# zlib as the PS5 projects pin it, from GitHub instead of zlib.net and WrapDB.
# Their build scripts use a file that is already in place and check it again.
DOWNLOADS = {
    ".deps/native/zlib/zlib-1.3.2.tar.gz": (
        "https://github.com/madler/zlib/releases/download/v1.3.2/zlib-1.3.2.tar.gz",
        "bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16"),
    ".deps/work/radv-src/subprojects/packagecache/zlib-1.3.1.tar.gz": (
        "https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz",
        "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23"),
    ".deps/work/radv-src/subprojects/packagecache/zlib_1.3.1-1_patch.zip": (
        "https://github.com/mesonbuild/wrapdb/releases/download/zlib_1.3.1-1/zlib_1.3.1-1_patch.zip",
        "e79b98eb24a75392009cec6f99ca5cdca9881ff20bfa174e8b8926d5c7a47095"),
}
HD_PACK = "automobili-lamborghini-rt64-hd.rtz"
HD_METADATA = "automobili-lamborghini-rt64-hd-metadata.zip"
HD_NOTICES = ["CREDITS.md", "LICENSE.md", "NOTICE.md", "PROVENANCE.md", "Lato-OFL.txt", "Yellowtail-APACHE-2.0.txt"]

# Mesa needs a newer Meson than Ubuntu 24.04 has.
MESON_PACKAGES = ["meson==1.11.1", "mako==1.3.10", "pyyaml==6.0.3", "packaging==25.0"]

SDL_SOURCES = [
    "src", "src/atomic", "src/audio", "src/audio/dummy", "src/audio/ps5", "src/core/unix", "src/cpuinfo", "src/dynapi",
    "src/events", "src/file", "src/filesystem/dummy", "src/haptic", "src/haptic/dummy", "src/hidapi",
    "src/joystick", "src/joystick/ps5", "src/loadso/dlopen", "src/locale",
    "src/locale/dummy", "src/misc", "src/misc/dummy", "src/power", "src/render", "src/render/software",
    "src/sensor", "src/sensor/dummy", "src/stdlib", "src/thread", "src/thread/pthread", "src/timer",
    "src/timer/unix", "src/video", "src/video/ps5", "src/video/yuv2rgb",
]
SDL_INCLUDES = ["include", "src/video/khronos"]
TEST_SOURCES = [ROOT / "ps5/console_test.cpp", ROOT / "ps5/platform.cpp", PLUME / "plume_vulkan.cpp"]
TEST_INCLUDES = [
    ROOT / "ps5", SOURCES / "SDL/include", PLUME, PLUME / "contrib/volk",
    PLUME / "contrib/Vulkan-Headers/include", PLUME / "contrib/VulkanMemoryAllocator/include",
]
# ps5/platform.cpp ends the title without a crash report and has functions that
# the console gives no title. The SDK's fork always fails; Dear ImGui would use
# it to open a web browser.
WRAPPED = ["exit", "_Exit", "quick_exit"]
PROVIDED = {"getcwd": "lambo_ps5_getcwd", "pathconf": "lambo_ps5_pathconf", "timegm": "lambo_ps5_timegm",
            "fork": "ps5_fork"}
# Their stubs satisfy the linker, but the console gives a title neither module,
# so a function that only they define is a null pointer at run time.
UNAVAILABLE_LIBRARIES = {"libkernel_sys.so", "libScePosixForWebKit.so"}


def run(*args, cwd=ROOT, env=None):
    subprocess.run([str(a) for a in args], cwd=cwd, env=env, check=True)


def output(*args, env=None):
    return subprocess.check_output([str(a) for a in args], text=True, env=env)


def fetch_dependency(name):
    url, revision = DEPS[name]
    destination = SOURCES / name
    if not destination.exists():
        run("git", "init", "-q", destination)
        run("git", "-C", destination, "remote", "add", "origin", url)
        run("git", "-C", destination, "fetch", "-q", "--depth", "1", "origin", revision)
        run("git", "-C", destination, "checkout", "-q", "--detach", "FETCH_HEAD")
    actual = output("git", "-C", destination, "rev-parse", "HEAD").strip()
    if actual != revision:
        raise RuntimeError(f"Unexpected {name} revision {actual}; remove {destination} to fetch it again")


def download(destination, url, digest):
    if destination.exists() and hashlib.sha256(destination.read_bytes()).hexdigest() == digest:
        return
    with urllib.request.urlopen(url) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != digest:
        raise RuntimeError(f"{url} does not match its pinned SHA-256")
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(data)


def find_clang():
    compiler = os.environ.get("PS5_CLANG") or shutil.which("clang-18") or shutil.which("clang")
    if not compiler:
        raise RuntimeError("clang was not found; see docs/PS5.md for the packages to install")
    builtins = Path(output(compiler, "--print-resource-dir").strip()) / "lib/linux/libclang_rt.builtins-x86_64.a"
    if not builtins.is_file():
        raise RuntimeError(f"{builtins} is missing; install libclang-rt-18-dev")
    return compiler


def find_linker():
    linker = shutil.which("ld.lld-18") or shutil.which("ld.lld")
    if not linker:
        raise RuntimeError("ld.lld was not found; install lld-18 (see docs/PS5.md for the packages to install)")
    return linker


def install_sdk():
    """Install the program's SDK from an export of its pinned revision."""
    source, revision = SOURCES / "PS5_PayloadSDK", DEPS["PS5_PayloadSDK"][1]
    with tempfile.TemporaryDirectory(prefix="lambo-ps5-sdk-") as temporary:
        archive = Path(temporary) / "sdk.tar"
        run("git", "-C", source, "archive", "-o", archive, revision)
        run("tar", "-x", "-f", archive, "-C", temporary)
        run("bash", Path(temporary) / "platform/tools/setup-sdk.sh", SDK, revision, SDK.parent)


def build_toolchain(env):
    """Install the SDKs and build the packaging tool and the Vulkan driver."""
    install_sdk()
    for path, (url, digest) in DOWNLOADS.items():
        download(VULKAN / path, url, digest)
    sdk_source = SOURCES / "PS5_PayloadSDK"
    if subprocess.run(["git", "-C", str(sdk_source), "cat-file", "-e", DRIVER_SDK_REVISION],
                      capture_output=True).returncode:
        run("git", "-C", sdk_source, "fetch", "-q", "--depth", "1", "origin", DRIVER_SDK_REVISION)
    run("bash", VULKAN / "tools/setup-native-dependencies.sh", env=env)
    if not NATIVE_TOOL.exists() or not (VULKAN / "runtime/libc.prx").exists():
        run("bash", VULKAN / "tools/rebuild-libc.sh", env=env)
    python = WORK / "meson"
    if not (python / "bin/meson").exists():
        run(sys.executable, "-m", "venv", python)
        run(python / "bin/python", "-m", "pip", "-q", "install", *MESON_PACKAGES)
    # Mesa's own generators need the same Python packages.
    meson_env = dict(env, MESON=str(python / "bin/meson"), PATH=f"{python / 'bin'}{os.pathsep}{env['PATH']}")
    run("bash", VULKAN / "tools/build-radv.sh", "release", env=meson_env)


def compile_objects(env, console_test):
    """Compile SDL, the startup code and maybe the test program; return the objects."""
    objects = WORK / "obj"
    shutil.rmtree(objects, ignore_errors=True)
    objects.mkdir(parents=True)
    wrapper = ["sh", VULKAN / "tooling/prospero-clang18"]
    sdl = SOURCES / "SDL"
    jobs = []

    def add(source, *flags):
        target = objects / (source.as_posix().strip("/").replace("/", "_") + ".o")
        jobs.append([*wrapper, "-O2", *flags, "-c", source, "-o", target])

    for directory in SDL_SOURCES:
        for source in sorted((sdl / directory).glob("*.c")):
            add(source, "-std=gnu11", *(f"-I{sdl / include}" for include in SDL_INCLUDES))
    for source in TEST_SOURCES if console_test else []:
        add(source, "-std=c++17", "-DNDEBUG", "-DPLUME_SDL_VULKAN_ENABLED=1",
            *(["-w"] if PLUME in source.parents else ["-Wall", "-Wextra"]),
            *(f"-isystem{include}" for include in TEST_INCLUDES))
    add(VULKAN / "tooling/native/app_crt.cpp", "-std=c++20", "-fno-exceptions", "-fno-rtti")
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        list(pool.map(lambda command: run(*command, env=env), jobs))
    return [job[-1] for job in jobs]


def build_game(env, jobs, compiler, linker):
    """Recompile the ROM and build the game's libraries; return linker inputs."""
    host = WORK / "host"
    run("cmake", "-S", ROOT / "android/host-tools", "-B", host, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release")
    run("cmake", "--build", host, "--target", "N64RecompCLI", "RSPRecomp", "file_to_c", "-j", jobs)
    # CMake compiles every funcs_*.c here, so one left by an earlier output would define its functions twice.
    for stale in (ROOT / "RecompiledFuncs").glob("funcs_*.c"):
        stale.unlink()
    run(host / "bin/N64Recomp", "lamborghini.us.toml")
    run(host / "bin/RSPRecomp", "aspMain.us.toml")
    game = WORK / "game"
    run("cmake", "-S", ROOT, "-B", game, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_TOOLCHAIN_FILE={ROOT / 'cmake/ps5/toolchain.cmake'}", f"-DLAMBO_HOST_TOOLS={host / 'bin'}",
        f"-DLAMBO_GUEST_CLANG={compiler}", f"-DLAMBO_GUEST_LINKER={linker}", env=env)
    run("cmake", "--build", game, "--target", "lamborghini_modern", "-j", jobs, env=env)
    program = game / "liblamborghini_modern.a"
    libraries = sorted(library for library in game.rglob("*.a") if library != program)
    return ["--whole-archive", program, "--no-whole-archive", "--start-group", *libraries, "--end-group"]


def build_stubs(env):
    """The SDK has no stubs for the graphics modules the driver calls."""
    stubs = []
    for library, source in (("libSceAgc", "agc_canary_link_stub.c"),
                            ("libSceAgcDriver", "agc_driver_canary_link_stub.c")):
        stub_object, stub = WORK / f"{library}.o", WORK / f"{library}.so"
        run("sh", VULKAN / "tooling/prospero-clang18", "-std=c11", "-O2", "-fPIC", "-c",
            VULKAN / "vendor/ps5/sdk/stubs" / source, "-o", stub_object, env=env)
        run(SDK / "bin/prospero-lld", "--shared", "-soname", f"{library}.prx", "-o", stub, stub_object)
        stubs.append(stub)
    return stubs


def link_recipe(env):
    """Read the driver project's own linker arguments from its shell recipe."""
    script = ('set -e; source "$1/tools/radv-link.sh"; radv_link_recipe "$1" "$2" "$3"; '
              'printf "%s\\0" "${radv_linker_script[@]}" "${radv_link_flags[@]}"; printf "\\0"; '
              'printf "%s\\0" "${radv_link_inputs[@]}"')
    flags, inputs = output("bash", "-c", script, "bash", VULKAN, SDK, RADV, env=env).split("\0\0")
    return flags.split("\0"), inputs.rstrip("\0").split("\0")


def dynamic_symbols(path, *flags):
    names = set()
    for line in output(SDK / "bin/llvm-nm", "-D", *flags, path).splitlines():
        kind, name = line.split()[-2:]
        # A weak import may be absent; its caller has to check for that.
        if kind != "w":
            names.add(name.split("@")[0])
    return names


def missing_imports(program, libraries):
    available = set()
    for library in libraries:
        if library.name not in UNAVAILABLE_LIBRARIES:
            available |= dynamic_symbols(library, "--defined-only")
    return sorted(dynamic_symbols(program, "--undefined-only") - available)


def link(inputs, env):
    stubs = build_stubs(env)
    libraries = sorted((SDK / "target/lib").glob("*.so"))
    flags, driver = link_recipe(env)
    program = WORK / "program.elf"
    # A name bound with --defsym would otherwise be exported, which the converter refuses.
    local_symbols = WORK / "platform.map"
    local_symbols.write_text("{ local: " + "".join(f"{name}; " for name in PROVIDED) + "};\n", encoding="utf-8")
    # The compiler lists the space it leaves for mod hooks in a section that
    # nothing reads. It lands where the converter puts the process parameters.
    discarded = WORK / "discard.ld"
    discarded.write_text("SECTIONS { /DISCARD/ : { *(__patchable_function_entries) } }\n", encoding="utf-8")
    # Mesa names thousands of optional functions weakly and tests them for null.
    # --no-dynamic-linker sets the absent ones to null here; without it LLD 18
    # lists them as imports, which the console's format cannot express.
    run(SDK / "bin/prospero-lld", *flags, "-T", discarded, "--eh-frame-hdr", "--exclude-libs=ALL", "--no-dynamic-linker",
        "--strip-debug", "--gc-sections", *(f"--wrap={name}" for name in WRAPPED),
        *(f"--defsym={name}={target}" for name, target in PROVIDED.items()),
        "--version-script", VULKAN / "tooling/native/app-symbols.map",
        "--version-script", local_symbols, "-e", "_start", "-o", program,
        *inputs, *stubs, *driver, "--as-needed", *libraries)
    missing = missing_imports(program, [*libraries, *stubs])
    if missing:
        raise RuntimeError("The console has no module with these functions: " + ", ".join(missing))
    converted = WORK / "eboot.elf"
    run(NATIVE_TOOL, "link", "--in", program, "--out", converted, "--stub-dir", SDK / "target/lib",
        *(argument for stub in stubs for argument in ("--stub", stub)),
        "--module-sdk", "0x02000009", "--companion-sdk", "0x08050001", "--file-name", "eboot.elf")
    return converted


def write_icon(path, size=512):
    """Draw the test picture's bands as the home-screen icon."""
    bands = (b"\xff\0\0", b"\0\xff\0", b"\0\0\xff", b"\xff\xff\xff")
    row = b"\0" + b"".join(band * (size // 4) for band in bands)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                     + chunk(b"IDAT", zlib.compress(row * size)) + chunk(b"IEND", b""))


def add_hd_textures(title, release):
    """Put the HD pack where the game looks for mods, turned off until the player wants it.

    The release folder holds the pack and its metadata ZIP as published. An update
    keeps the player's own choice, which is in data/mods.json.
    """
    pack = title / "data/mods" / HD_PACK
    pack.parent.mkdir(parents=True)
    shutil.copyfile(release / HD_PACK, pack)
    with zipfile.ZipFile(pack, "a", zipfile.ZIP_DEFLATED) as archive:
        # Python cannot unpack the textures' compression, so leave them as they
        # are and replace only this entry in the directory at the end.
        manifest = json.loads(archive.read("mod.json"))
        archive.filelist.remove(archive.NameToInfo.pop("mod.json"))
        archive.writestr("mod.json", json.dumps(manifest | {"enabled_by_default": False}, indent=2) + "\n")
    notices = title / "licenses/hd-textures"
    notices.mkdir()
    with zipfile.ZipFile(release / HD_METADATA) as metadata:
        for name in HD_NOTICES:
            (notices / name).write_bytes(metadata.read(name))
    # The program that copies the title owns this folder, and the game saves in it.
    for folder in (title / "data", pack.parent):
        folder.chmod(0o777)


def content_version():
    """The project's version as the console writes it: 1.0.1 is 01.000.001."""
    project = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    major, minor, patch = map(int, re.search(r"project\(lamborghini_modern VERSION (\d+)\.(\d+)\.(\d+)", project).groups())
    return f"{major:02}.{minor:03}.{patch:03}"


def package(converted, console_test, hd_textures=None):
    parameters = ROOT / "ps5/sce_sys" / ("console-test.json" if console_test else "game.json")
    values = json.loads(parameters.read_text(encoding="utf-8"))
    if not console_test:
        values["contentVersion"] = content_version()
    title = ROOT / "dist" / values["titleId"]
    shutil.rmtree(title, ignore_errors=True)
    for directory in ("sce_sys", "sce_module", "licenses"):
        (title / directory).mkdir(parents=True)
    run(NATIVE_TOOL, "self", "--sign", "--in", converted, "--out", title / "eboot.bin", "--magic", "0x1D3D154F")
    run(NATIVE_TOOL, "self", "--inspect", "--file", title / "eboot.bin")
    (title / "sce_sys/param.json").write_text(json.dumps(values, indent=2) + "\n", encoding="utf-8")
    shutil.copy2(VULKAN / "runtime/libc.prx", title / "sce_module")
    if console_test:
        write_icon(title / "sce_sys/icon0.png")
        shutil.copy2(ROOT / "LICENSE", title / "LICENSE")
        shutil.copy2(PLUME / "LICENSE", title / "licenses/plume.txt")
    else:
        shutil.copy2(ROOT / "assets/frontend/lambo-fan-art.png", title / "sce_sys/icon0.png")
        shutil.copytree(WORK / "game/assets", title / "assets")
        # Names the game's functions in a crash report.
        shutil.copy2(ROOT / "lamborghini.syms.toml", title)
        shutil.copy2(SOURCES / "freetype/docs/FTL.TXT", title / "licenses/FreeType.txt")
        stage_release_notices(title, "linux")
        if hd_textures:
            add_hd_textures(title, hd_textures)
    shutil.copy2(SOURCES / "SDL/LICENSE.txt", title / "licenses/SDL.txt")
    shutil.copy2(VULKAN / "LICENSE", title / "licenses/PS5_Vulkan.txt")
    shutil.copy2(SOURCES / "PS5_PayloadSDK/LICENSE", title / "licenses/PS5_PayloadSDK.txt")
    shutil.copytree(SOURCES / "PS5_Mesa/licenses", title / "licenses/Mesa")
    (title / "licenses/SOURCES.txt").write_text(
        "Built from this project and:\n" + "".join(f"{url} at {revision}\n" for url, revision in DEPS.values()),
        encoding="utf-8")
    for file in title.rglob("*"):
        if file.suffix.lower() in (".z64", ".v64", ".n64", ".mpk", ".pak"):
            raise RuntimeError(f"Forbidden game data in the title: {file}")
    return title


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--console-test", action="store_true", help="Build the console test instead of the game")
    parser.add_argument("--hd-textures", type=Path, metavar="FOLDER",
                        help=f"Include the HD pack from a folder with {HD_PACK} and {HD_METADATA}")
    parser.add_argument("--jobs", type=int, default=min(os.cpu_count() or 4, 12))
    args = parser.parse_args()
    if not args.console_test and not (ROOT / "Automobili Lamborghini (USA).z64").is_file():
        parser.error("Place your USA ROM at the repository root before building the game")
    if args.hd_textures:
        if args.console_test:
            parser.error("The console test has no textures")
        for name in (HD_PACK, HD_METADATA):
            if not (args.hd_textures / name).is_file():
                parser.error(f"{args.hd_textures / name} is missing")
    run("git", "submodule", "update", "--init", "--recursive")
    with ThreadPoolExecutor() as pool:
        list(pool.map(fetch_dependency, DEPS))
    apply_platform("ps5")
    compiler = find_clang()
    linker = "" if args.console_test else find_linker()
    env = dict(os.environ, PS5_PAYLOAD_SDK=str(SDK), PS5_CLANG=compiler)
    build_toolchain(env)
    inputs = compile_objects(env, args.console_test)
    if not args.console_test:
        inputs += build_game(env, args.jobs, compiler, linker)
    title = package(link(inputs, env), args.console_test, args.hd_textures)
    print(f"Built {title}")


if __name__ == "__main__":
    main()
