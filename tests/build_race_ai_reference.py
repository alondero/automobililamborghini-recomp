"""Build the complete USA race/AI control ROM oracle.

The oracle is generated independently from the production recompile config.
Only the port's race-table relocations are shared. Two frozen test hooks replace
the old host maneuver-cap substitutions; they are never linked into the game.
Generated ROM code stays in the build directory.
"""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "scripts"), str(ROOT / "tests")]
from race_field_patches import ROM_SHA256, references  # noqa: E402
from reference_hooks import oracle_hooks  # noqa: E402

BODY_SHA256 = "19ac91a9c8736901a6a6e6623da8ce2019ef2f2c20b01886d1166c99db8a1594"
VRAM = 0x8002C77C
SIZE = 0x45DC
CALLEES = {
    "func_80029DCC", "func_8002A070", "func_80037F5C", "func_80066F84",
    "func_80075720", "func_80075730", "func_800758F0",
}


def build(recompiler, output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom_path = ROOT / "Automobili Lamborghini (USA).z64"
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError("Race AI oracle requires the verified USA ROM")
    if hashlib.sha256(rom[0x2D37C:0x2D37C + SIZE]).hexdigest() != BODY_SHA256:
        raise ValueError("Race AI oracle body differs from verified function")
    sections = tomllib.loads((ROOT / "lamborghini.syms.toml").read_text(encoding="utf-8"))["section"]
    name = "func_8002D37C"
    target = next(f for s in sections for f in s["functions"] if f["name"] == name)
    assert target["vram"] == VRAM and target["size"] == SIZE
    symbols = output / "symbols.toml"
    text = ""
    for section in sections:
        text += "[[section]]\n"
        for key, value in section.items():
            if key != "functions":
                text += f"{key}={json.dumps(value)}\n"
        selected = [f for f in section["functions"]
                    if f["name"] == name or f["name"] in CALLEES]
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
    relocation = references(rom, [(name, VRAM, SIZE)])
    assert len(relocation) == 137
    for _, pc, _, code in relocation:
        text += f'[[patches.instruction]]\nfunc="{name}"\nvram={pc}\nvalue=0\n'
        text += f'[[patches.hook]]\nfunc="{name}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    for pc, code in oracle_hooks((
        (0x8002FEFC,
         "{ extern unsigned int race_reference_cap(uint8_t*); "
         "ctx->r1 = SIGNED(ctx->r24) < (int64_t)(race_reference_cap(rdram) + 1u); }"),
        (0x8002FF14,
         "{ extern unsigned int race_reference_cap(uint8_t*); "
         "ctx->r8 = race_reference_cap(rdram); }"),
    )):
        text += f'[[patches.hook]]\nfunc="{name}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    config = output / "race_ai_reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    definition = "RECOMP_FUNC void func_8002D37C("
    assert code.count(definition) == 1
    (output / "race_ai_reference.c").write_text(
        code.replace(definition, "RECOMP_FUNC void func_8002D37C_reference("), encoding="utf-8")


if __name__ == "__main__":
    build(Path(sys.argv[1]).resolve(), sys.argv[2])
