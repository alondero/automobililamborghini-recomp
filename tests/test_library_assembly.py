"""Hand-written system-library assembly must assemble to the ROM's exact bytes.

Each function of guest/os/*.s has its own section, .text.NAME, which is linked at
the function's original address. That makes calls, branches and address
constants comparable, so an equal range is a complete proof for its bytes.
"""
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import unittest

from tests.build_library_code import ROOT, functions

FLAGS = ["-target", "mips", "-mabi=32", "-mcpu=mips3", "-mno-abicalls", "-fno-pic", "-Wall", "-Werror"]
ROM = ROOT / "Automobili Lamborghini (USA).z64"


def assemble(source, folder, clang="clang", linker="ld.lld"):
    """{name: (original address, bytes)} for every function section of a source."""
    names = re.findall(r'^\s*\.section\s+"?\.text\.(\w+)', source.read_text(encoding="utf-8"), re.M)
    table = functions()
    obj, elf, script = folder / f"{source.stem}.o", folder / f"{source.stem}.elf", folder / f"{source.stem}.ld"
    subprocess.run([clang, *FLAGS, "-c", str(source), "-o", str(obj)], check=True)
    script.write_text("".join(f"PROVIDE({name} = {vram:#x});\n" for name, (vram, _) in sorted(table.items())) +
                      "SECTIONS {\n" +
                      "".join(f"  .text.{name} {table[name][0]:#x} : {{ *(.text.{name}) }}\n"
                              for name in sorted(names, key=lambda n: table[n][0])) +
                      "  /DISCARD/ : { *(.text) *(.data) *(.bss) *(.MIPS.*) *(.reginfo) *(.pdr) }\n}\n", encoding="utf-8")
    subprocess.run([linker, "-nostdlib", "-T", str(script), "-e", "0", str(obj), "-o", str(elf)], check=True)
    data = elf.read_bytes()
    offset, count = struct.unpack_from(">I", data, 0x20)[0], struct.unpack_from(">H", data, 0x30)[0]
    at = {}
    for i in range(count):
        section = struct.unpack_from(">10I", data, offset + i * 40)
        if section[1] == 1 and section[2] & 2:
            at[section[3]] = data[section[4]:section[4] + section[5]]
    return {name: (table[name][0], at[table[name][0]]) for name in names}


@unittest.skipUnless(ROM.exists(), "USA ROM not present")
@unittest.skipUnless(shutil.which("clang") and shutil.which("ld.lld"), "Clang and LLD not present (needed with the ROM)")
class LibraryAssemblyTests(unittest.TestCase):
    def test_every_function_matches_the_rom_bytes(self):
        rom = ROM.read_bytes()
        checked = 0
        with tempfile.TemporaryDirectory() as folder:
            for source in sorted((ROOT / "guest/os").glob("*.s")):
                for name, (vram, code) in assemble(source, Path(folder)).items():
                    with self.subTest(source=source.name, function=name):
                        start = vram - 0x80000000 + 0xC00
                        size = functions()[name][1]
                        self.assertGreaterEqual(size, len(code))
                        self.assertEqual(code.hex(" ", 4), rom[start:start + len(code)].hex(" ", 4))
                        self.assertFalse(any(rom[start + len(code):start + size]), "only padding may be left over")
                        checked += 1
        self.assertGreater(checked, 0)


if __name__ == "__main__":
    unittest.main()
