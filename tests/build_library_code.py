"""Compile recovered system-library source for the interpreter in mips_parity.h.

Usage: build_library_code.py SOURCE OUTPUT NAME[,NAME...]

These sources are not part of the game: the host runs its own version of this
code, or the recompiler keeps the original. The build therefore needs only Clang
and LLD, and may use coprocessor 0 and cache instructions that N64Recomp rejects.
NAME=0xSIZE gives a size that differs from lamborghini.syms.toml.
Assembly sources are byte-compared instead: see test_library_assembly.py.
"""
import argparse
from pathlib import Path
import re
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
FLAGS = ["-mabi=32", "-O2", "-G0", "-mno-abicalls", "-fno-pic", "-ffreestanding", "-fno-builtin",
         "-fno-strict-aliasing", "-ffp-contract=off", "-fno-jump-tables", "-fomit-frame-pointer",
         "-mno-check-zero-division", "-mno-odd-spreg", "-Wall", "-Wextra", "-Werror"]


def functions():
    text = (ROOT / "lamborghini.syms.toml").read_text(encoding="utf-8")
    return {name: (int(vram, 16), int(size, 16)) for name, vram, size in
            re.findall(r'name = "(\w+)", vram = (0x[0-9a-fA-F]+), size = (0x[0-9a-fA-F]+)', text)}


def symbols(elf):
    """Function and label addresses of a big-endian ELF32 file."""
    offset, count = struct.unpack_from(">I", elf, 0x20)[0], struct.unpack_from(">H", elf, 0x30)[0]
    sections = [struct.unpack_from(">10I", elf, offset + i * 40) for i in range(count)]
    found = {}
    for section in sections:
        if section[1] != 2:
            continue
        strings = sections[section[6]][4]
        for at in range(section[4], section[4] + section[5], 16):
            name, value = struct.unpack_from(">II", elf, at)
            end = elf.index(0, strings + name)
            found[elf[strings + name:end].decode()] = value
    return found


def build(source, output, names, clang="clang", linker="ld.lld", zig=None):
    output.mkdir(parents=True, exist_ok=True)
    table = functions()
    sizes = {}
    for item in names:
        name, _, size = item.partition("=")
        sizes[name] = int(size, 16) if size else table[name][1]
    obj, elf, script = output / "library.o", output / "library.elf", output / "library.ld"
    compiler = [zig, "cc"] if zig else [clang]
    # Zig's target features override Clang's -m flags, as in build_guest_patches.py.
    target = (["-target", "mips-freestanding", "-mcpu=mips2+noabicalls+nooddspreg"] if zig else
              ["-target", "mips", "-mcpu=mips2"])
    subprocess.run([*compiler, *target, *FLAGS, "-c", str(source), "-o", str(obj)], check=True)
    # Weak, so a function the source defines keeps its own address.
    script.write_text("".join(f"PROVIDE({name} = {vram:#x});\n" for name, (vram, _) in sorted(table.items())) +
                      "SECTIONS {\n  . = 0x80801000;\n  .image : { *(.text*) *(.rodata*) *(.data*) }\n"
                      "  .bss : { *(.bss*) *(COMMON) }\n  ASSERT(SIZEOF(.bss) == 0, \"no writable statics\")\n"
                      "  /DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.pdr) *(.comment) *(.note*) *(.eh_frame*) *(.got) }\n}\n",
                      encoding="utf-8")
    subprocess.run([*([zig, "ld.lld"] if zig else [linker]), "-nostdlib", "-T", str(script), "-e", "0", str(obj), "-o", str(elf)], check=True)
    data = elf.read_bytes()
    found = symbols(data)
    offset, count = struct.unpack_from(">I", data, 0x20)[0], struct.unpack_from(">H", data, 0x30)[0]
    image = b""
    for i in range(count):
        section = struct.unpack_from(">10I", data, offset + i * 40)
        if section[3] == 0x80801000:
            image = data[section[4]:section[4] + section[5]]
    rows = []
    for name, size in sizes.items():
        if not 0x80801000 <= found.get(name, 0) < 0x80900000:
            raise SystemExit(f"{source.name} does not define {name}")
        rows.append(f'    {{"{name}", {table[name][0]:#x}u, {size:#x}u, {found[name]:#x}u}},')
    (output / "library_code.inc").write_text(
        "// Generated from guest/os; do not edit.\n"
        "struct LibraryFunction { const char* name; unsigned int original, size, guest; };\n"
        "static const LibraryFunction library_functions[] = {\n" + "\n".join(rows) + "\n};\n"
        "static const unsigned char library_code[] = {\n" +
        "\n".join(",".join(f"0x{b:02x}" for b in image[i:i + 24]) + "," for i in range(0, len(image), 24)) +
        "\n};\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("names")
    parser.add_argument("--clang", default="clang")
    parser.add_argument("--linker", default="ld.lld")
    parser.add_argument("--zig", help="Use Zig's bundled Clang and LLD")
    args = parser.parse_args()
    build(args.source, args.output, args.names.split(","), args.clang, args.linker, args.zig)


if __name__ == "__main__":
    main()
