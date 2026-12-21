"""Build the complete USA vehicle physics ROM oracle.

The oracle is generated independently from the production recompile config.
Only the port's race-table relocations are shared. The original body had no
other generated hook, so there is nothing else to freeze. Generated ROM code
stays in the build directory.
"""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from race_field_patches import ROM_SHA256, references  # noqa: E402

BODY_SHA256 = "2c0a9c713bd5092b68fe29bfad6274f3b1f3fe80aa6e37b4345187ba84d7eb64"
NAME = "func_8001EC1C"
ROM_OFFSET = 0x1EC1C
VRAM = 0x8001E01C
SIZE = 0x6AA4
RELOCATIONS = 174
CALLEES = {
    "func_800139DC", "func_80025834", "func_80037780", "func_80066F84",
    "func_80075720", "func_80075730", "func_800758F0",
}


def build(recompiler, output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom_path = ROOT / "Automobili Lamborghini (USA).z64"
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError("Vehicle physics oracle requires the verified USA ROM")
    if hashlib.sha256(rom[ROM_OFFSET:ROM_OFFSET + SIZE]).hexdigest() != BODY_SHA256:
        raise ValueError("Vehicle physics oracle body differs from verified function")
    sections = tomllib.loads((ROOT / "lamborghini.syms.toml").read_text(encoding="utf-8"))["section"]
    target = next(f for s in sections for f in s["functions"] if f["name"] == NAME)
    assert target["vram"] == VRAM and target["size"] == SIZE
    symbols = output / "symbols.toml"
    text = ""
    for section in sections:
        text += "[[section]]\n"
        for key, value in section.items():
            if key != "functions":
                text += f"{key}={json.dumps(value)}\n"
        selected = [f for f in section["functions"] if f["name"] == NAME or f["name"] in CALLEES]
        text += "functions=[\n" + ",\n".join(
            "{name=" + json.dumps(f["name"]) +
            f',vram={f["vram"]},size={f["size"]}' + "}" for f in selected) + "\n]\n"
    symbols.write_text(text, encoding="utf-8")
    text = "[input]\n" + "\n".join(f"{k}={json.dumps(str(v))}" for k, v in {
        "recomp_include": '#include "lambo_guest_calls.h"',
        "symbols_file_path": symbols.as_posix(),
        "rom_file_path": rom_path.as_posix(),
        "output_func_path": output.as_posix(),
    }.items()) + "\nsingle_file_output=true\n[patches]\nignored=" + json.dumps(sorted(CALLEES)) + "\n"
    relocation = references(rom, [(NAME, VRAM, SIZE)])
    assert len(relocation) == RELOCATIONS
    for _, pc, _, code in relocation:
        text += f'[[patches.instruction]]\nfunc="{NAME}"\nvram={pc}\nvalue=0\n'
        text += f'[[patches.hook]]\nfunc="{NAME}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    config = output / "physics_reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    definition = f"RECOMP_FUNC void {NAME}("
    assert code.count(definition) == 1
    (output / "physics_reference.c").write_text(
        code.replace(definition, f"RECOMP_FUNC void {NAME}_reference("), encoding="utf-8")


if __name__ == "__main__":
    build(Path(sys.argv[1]).resolve(), sys.argv[2])
