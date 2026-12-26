#!/usr/bin/env python3
"""Generate the Miyoo Mini recompiler inputs from the checked-in USA symbols.

Usage: gen_miyoo_recomp.py <rom.z64> <outdir>

Reads lamborghini.syms.toml and the stubs/ignored lists of lamborghini.us.toml
(both written by gen_syms_toml.py) and writes, into <outdir>:

  lambo.syms.toml      the same functions, libultra routes renamed hle_<name>
  lambo.recomp.toml    N64Recomp config: stock game code, no desktop patches
  lambo_functable.c    every function by address, for calls through pointers
  lambo_hle.h          declarations of the functions the handheld runtime provides
  lambo_layout.h       boot layout constants

The desktop config's instruction patches and hooks (16-car fields in extended
RAM, widescreen, RT64 extensions, mods) are left out: the handheld maps exactly
8 MB of N64 RAM and runs the retail code. Everything written here is derived
from the player's ROM layout and stays in the build tree.
"""
import hashlib
import sys
import tomllib
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SYMS = REPO / "lamborghini.syms.toml"
CONFIG = REPO / "lamborghini.us.toml"
ROM_SHA1 = "78b36b48040426478011caef5e11884af2e80375"

# Game functions the handheld runtime replaces (miyoo/hh/hh_lambo.c). The same
# set the desktop port overrides in src/libultra_stubs.c and
# src/lambo_audio_override.cpp.
NATIVE = [
    "func_8007F780",  # raw Joybus SI read
    "func_8007FFF0",  # alSynAddPlayer: first dispatch deferred
    "func_80079720",  # sound-player status getter: yields
    "func_8006A7A0", "func_8006A82C", "func_8006A8B4", "func_8006A910",  # rumble requests
    "func_8007AC78", "func_8007AB10",  # osMotorStart / osMotorStop
]

# libultra's 64-bit arithmetic helpers, in C in miyoo/hh/hh_mips64.c. They are the only functions that use a MIPS
# register's upper half, so without them the handheld keeps registers in 32 bits (scripts/opt_miyoo_recomp.py checks).
WIDE_HELPERS = [
    "func_8007DD80", "func_8007DDAC", "func_8007DDE8", "func_8007DE24", "func_8007DE50",
    "func_8007DE8C", "func_8007DEE8", "func_8007DF18", "func_8007DF78", "func_8007E014",
]
NATIVE += WIDE_HELPERS

# Console OS helpers whose retail bodies are never reached on the handheld: the
# hh_os runtime replaces the libultra thread scheduler and every caller of these
# helpers is one of those replaced bodies. func_8007D95C saves 64-bit registers,
# which the 32-bit recompiler context cannot hold, so opt_miyoo_recomp.py refuses
# its recompiled body. Leave them trapped rather than emitting them.
HANDHELD_UNREACHABLE = [
    "func_8007D95C",  # give up the processor; called by the replaced libultra OS
]

# Replaced on desktop by readable sources in guest/, which the handheld does
# not build: the retail bodies are recompiled instead, except those the handheld
# runtime replaces itself.
RETAIL_BODIES = frozenset(
    entry["symbol"] for entry in
    tomllib.loads((REPO / "decompilation.toml").read_text(encoding="utf-8"))["replacement"]) - frozenset(NATIVE)

# Hooks the retail code needs on any host. Both mirror hooks in
# gen_syms_toml.py's PATCH_BLOCKS.
#
# 1. The boot thread's main loop polls two queues without blocking. On the N64
#    an interrupt cuts in; the cooperative handheld scheduler needs a wait here.
# 2. State 7 loads the race over the menu's assets while up to two menu frames
#    are still queued for drawing. The N64 draws them before the slow cartridge
#    read lands; a host reads the cartridge at once. Hold the state dispatcher
#    until the frame-completion counter at 0x80098270 drains.
HOOKS = '''
[[patches.hook]]
func = "func_800028D0"
before_vram = 0x80001CD0
text = "if (MEM_H(0, (gpr)(int32_t)0x800CE6ACu) == 7 && MEM_H(0, (gpr)(int32_t)0x80098270u) > 0) return;"
[[patches.hook]]
func = "BootLoadInitialAssets"
before_vram = 0x80001CA4
text = "{ extern void hh_lambo_main_loop_idle(void); hh_lambo_main_loop_idle(); }"
'''


def is_libultra(name):
    return name.startswith("os") or name.startswith("__os")


def plan(section, patches):
    """Decide what each function becomes. Pure: no ROM or file access."""
    funcs = [(f["name"], f["vram"], f["size"]) for f in section["functions"]]
    present = {name for name, _, _ in funcs}

    hle = {name: "hle_" + name for name in present if is_libultra(name)}
    missing = [name for name in NATIVE if name not in present]
    if missing:
        sys.exit(f"ERROR: native overrides absent from the symbols: {missing}")

    stubs = [name for name in patches["stubs"] if name in present]
    # Ignored functions get no recompiled body. Those without a runtime
    # replacement are unreachable on desktop too; the function table traps them.
    ignored = [name for name in patches["ignored"] if name in present and name not in RETAIL_BODIES]
    ignored = [name for name in ignored if name not in stubs] + [n for n in WIDE_HELPERS if n not in patches["ignored"]]
    ignored += [name for name in HANDHELD_UNREACHABLE if name in present]
    trapped = [name for name in ignored if name not in NATIVE]
    ignored_out = sorted(set(ignored) | set(hle.values()))
    return funcs, hle, stubs, ignored_out, trapped


def load_inputs():
    section = tomllib.loads(SYMS.read_text(encoding="utf-8"))["section"][0]
    patches = tomllib.loads(CONFIG.read_text(encoding="utf-8"))["patches"]
    return section, patches


def build(rom_path, out):
    rom = Path(rom_path).read_bytes()
    if hashlib.sha1(rom).hexdigest() != ROM_SHA1:
        sys.exit("ERROR: not Automobili Lamborghini (USA) in z64 byte order")

    section, patches = load_inputs()
    funcs, hle, stubs, ignored_out, trapped = plan(section, patches)

    out.mkdir(parents=True, exist_ok=True)
    lines = [
        "[[section]]",
        'name = ".text"',
        f"rom = {section['rom']:#x}",
        f"vram = {section['vram']:#010x}",
        f"size = {section['size']:#x}",
        "",
        "functions = [",
    ]
    for name, vram, size in funcs:
        lines.append(f'    {{ name = "{hle.get(name, name)}", vram = {vram:#010x}, size = {size:#x} }},')
    lines.append("]")
    (out / "lambo.syms.toml").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")

    def toml_array(names):
        return "[\n" + "".join(f'    "{n}",\n' for n in names) + "]"

    cfg = f'''[input]
symbols_file_path = "lambo.syms.toml"
rom_file_path = "{Path(rom_path).resolve().as_posix()}"
output_func_path = "funcs"
recomp_include = "#include \\"recomp.h\\"\\n#include \\"lambo_hle.h\\""
functions_per_output_file = 40

[patches]
stubs = {toml_array(stubs)}
ignored = {toml_array(ignored_out)}
{HOOKS}'''
    (out / "lambo.recomp.toml").write_text(cfg, encoding="utf-8", newline="\n")

    trap = set(trapped)
    with open(out / "lambo_functable.c", "w", encoding="utf-8", newline="\n") as f:
        f.write('#include "recomp.h"\n#include "funcs.h"\n#include "lambo_hle.h"\n')
        f.write("void hh_recomp_stub(uint32_t, recomp_context *);\n")
        for name, vram, _ in funcs:
            if name in trap:
                f.write(f"static void trap_{vram:08X}(uint8_t *rdram, recomp_context *ctx) "
                        f"{{ hh_recomp_stub(0x{vram:08X}u, ctx); }}\n")
        f.write("const struct hh_func_ent { uint32_t vram; recomp_func_t *fn; } hh_func_table[] = {\n")
        for name, vram, _ in sorted(funcs, key=lambda fn: fn[1]):
            target = f"trap_{vram:08X}" if name in trap else hle.get(name, name)
            f.write(f"    {{ 0x{vram:08X}u, {target} }},\n")
        f.write(f"}};\nconst unsigned hh_func_count = {len(funcs)};\n")

    with open(out / "lambo_hle.h", "w", encoding="utf-8", newline="\n") as f:
        f.write("#pragma once\n")
        for name in sorted(set(hle.values()) | set(NATIVE)):
            f.write(f"void {name}(uint8_t *rdram, recomp_context *ctx);\n")

    with open(out / "lambo_layout.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"#define LAMBO_ENTRY 0x{section['vram']:08X}u\n")
        f.write(f"#define LAMBO_BOOT_ROM 0x{section['rom']:X}u\n")
        f.write(f"#define LAMBO_ROM_SIZE 0x{len(rom):X}u\n")

    print(f"gen_miyoo_recomp: {len(funcs)} functions, {len(hle)} libultra routes, "
          f"{len(NATIVE)} native, {len(stubs)} stubs, {len(trapped)} trapped")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    build(sys.argv[1], Path(sys.argv[2]))
