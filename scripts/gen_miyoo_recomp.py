#!/usr/bin/env python3
"""Generate the Miyoo Mini recompiler inputs from the checked-in USA symbols.

Usage: gen_miyoo_recomp.py <rom.z64> <outdir>
       gen_miyoo_recomp.py --guest <guest build dir> <outdir>

The first form reads lamborghini.syms.toml and the stubs/ignored lists of
lamborghini.us.toml (both written by gen_syms_toml.py) and writes, into <outdir>:

  lambo.syms.toml      the same functions, libultra routes renamed hle_<name>
  lambo.recomp.toml    N64Recomp config for the game code that has no source
  lambo_functable.c    every function by address, for calls through pointers
  lambo_hle.h          declarations of the functions the handheld runtime provides
  lambo_layout.h       boot layout constants

Functions listed in decompilation.toml come from the readable sources in guest/,
as on desktop. scripts/build_guest_patches.py compiles and recompiles those. The
second form takes its output and writes:

  funcs/funcs_guest.c  the guest functions, for this runtime
  funcs/guest_funcs.h  their declarations
  lambo_guest_data.h   their constants, loaded into N64 RAM at boot

The guest sources ask the host for every enhancement through calls that
miyoo/hh/hh_enhance.c answers. Everything written here stays in the build tree.
"""
import hashlib
import re
import struct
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

# Readable sources in guest/ replace these, as on desktop. They get no body from the ROM.
GUEST_BODIES = frozenset(
    entry["symbol"] for entry in
    tomllib.loads((REPO / "decompilation.toml").read_text(encoding="utf-8"))["replacement"])

# The runtime adapters the guest sources call, by the name this runtime gives them.
OS_ADAPTER = re.compile(r"\b(os[A-Z]\w*)_recomp\b")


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
    ignored = [name for name in patches["ignored"] if name in present]
    ignored = [name for name in ignored if name not in stubs] + [n for n in WIDE_HELPERS if n not in patches["ignored"]]
    trapped = [name for name in ignored if name not in NATIVE and name not in GUEST_BODIES]
    ignored_out = sorted(set(ignored) | GUEST_BODIES | set(hle.values()))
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
'''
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
        for name in sorted(set(hle.values()) | set(NATIVE) | GUEST_BODIES):
            f.write(f"void {name}(uint8_t *rdram, recomp_context *ctx);\n")

    with open(out / "lambo_layout.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"#define LAMBO_ENTRY 0x{section['vram']:08X}u\n")
        f.write(f"#define LAMBO_BOOT_ROM 0x{section['rom']:X}u\n")
        f.write(f"#define LAMBO_ROM_SIZE 0x{len(rom):X}u\n")

    print(f"gen_miyoo_recomp: {len(funcs)} functions, {len(hle)} libultra routes, "
          f"{len(NATIVE)} native, {len(stubs)} stubs, {len(trapped)} trapped, {len(GUEST_BODIES)} from guest/")


def elf_sections(elf):
    """{section name: (address, bytes)} of a big-endian ELF32 file, and its relocations as (address, type, value)."""
    if elf[:6] != b"\x7fELF\x01\x02":
        sys.exit("ERROR: the guest build is not a big-endian ELF32 file")
    offset, = struct.unpack_from(">I", elf, 0x20)
    size, count, names = struct.unpack_from(">HHH", elf, 0x2E)
    headers = [struct.unpack_from(">10I", elf, offset + i * size) for i in range(count)]

    def body(header):
        return b"" if header[1] == 8 else elf[header[4]:header[4] + header[5]]  # 8: SHT_NOBITS

    strings = body(headers[names])
    sections, relocations = {}, []
    for header in headers:
        name = strings[header[0]:strings.index(b"\0", header[0])].decode()
        sections[name] = (header[3], body(header))
        if header[1] == 9:  # SHT_REL
            symbols = body(headers[header[6]])
            for at, info in struct.iter_unpack(">II", body(header)):
                value, = struct.unpack_from(">I", symbols, (info >> 8) * 16 + 4)
                relocations.append((at, info & 0xFF, value))
    return sections, relocations


def guest_data(elf):
    """(address, bytes) of the guest constants. A stored pointer to guest code has no entry in the function table."""
    sections, relocations = elf_sections(elf)
    code = [(address, address + len(data)) for name in (".recomp_patch", ".text")
            for address, data in [sections.get(name, (0, b""))]]
    for at, kind, value in relocations:
        if kind == 2 and any(start <= value < end for start, end in code):  # 2: R_MIPS_32
            sys.exit(f"ERROR: the guest data at {at:#010x} points at guest code ({value:#010x})")
    pieces = [sections[name] for name in (".rodata", ".data") if name in sections and sections[name][1]]
    if not pieces:
        return 0, b""
    first = min(address for address, _ in pieces) & ~3
    image = bytearray(max(address + len(data) for address, data in pieces) - first)
    for address, data in pieces:
        image[address - first:address - first + len(data)] = data
    return first, bytes(image)


def adapt_guest(source):
    """N64Recomp's guest C, for this runtime: its includes and its names for the OS calls."""
    source = source.replace('#include "lambo_guest_calls.h"\n#include "funcs.h"\n',
                            '#include "recomp.h"\n#include "lambo_hle.h"\n#include "guest_funcs.h"\n', 1)
    if '#include "guest_funcs.h"' not in source:
        sys.exit("ERROR: the guest C does not start with the expected includes")
    return OS_ADAPTER.sub(r"hle_\1", source)


def install_guest(guest, out):
    source = adapt_guest((guest / "guest_patches.c").read_text(encoding="utf-8"))
    header = (guest / "funcs.h").read_text(encoding="utf-8")
    missing = [name for name in sorted(GUEST_BODIES) if f"RECOMP_FUNC void {name}(" not in source]
    if missing:
        sys.exit(f"ERROR: the guest build has no body for {missing}")
    (out / "funcs").mkdir(parents=True, exist_ok=True)
    (out / "funcs/funcs_guest.c").write_text(source, encoding="utf-8", newline="\n")
    (out / "funcs/guest_funcs.h").write_text(header, encoding="utf-8", newline="\n")
    address, data = guest_data((guest / "guest_patches.elf").read_bytes())
    rows = "".join("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 16]) + ",\n" for i in range(0, len(data), 16))
    (out / "lambo_guest_data.h").write_text(
        f"#define LAMBO_GUEST_DATA 0x{address:08X}u\n"
        f"static const unsigned char lambo_guest_data[] = {{\n{rows}}};\n", encoding="utf-8", newline="\n")
    print(f"gen_miyoo_recomp: {len(GUEST_BODIES)} guest replacements, {len(data)} bytes of guest data")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--guest":
        install_guest(Path(sys.argv[2]), Path(sys.argv[3]))
    elif len(sys.argv) == 3:
        build(sys.argv[1], Path(sys.argv[2]))
    else:
        sys.exit(__doc__)
