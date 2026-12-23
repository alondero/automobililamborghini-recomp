"""Build the complete USA race frame state machine ROM oracle.

The oracle is generated independently from the production recompile config.
Only the port's race-table relocations are shared. The frozen hook table below
is a copy of the instruction-offset hooks that the guest source replaced; it is
never linked into the game. Generated ROM code stays in the build directory.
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

NAME = "func_800030F8"
BODY_SHA256 = "8e7a775cc2f875aac1e80c7117f0093e5b66f5b02c835b0f55ba7b8885120eb0"
VRAM = 0x800024F8
ROM_OFFSET = 0x30F8
SIZE = 0x2F20
RELOCATIONS = 52
CALLEES = {
    "func_80008E90", "func_80008ECC", "func_80009158", "func_8000A6C0", "func_8000F068",
    "func_800102D8", "func_800152BC", "func_800165FC", "func_80019D20", "func_800256C0",
    "func_8002807C", "func_80031960", "func_80032450", "func_80036854", "func_80050860",
    "func_800657CC", "func_80066F84", "func_800671F8", "func_80067328", "func_800673A0",
    "func_80067428", "func_800676B4", "func_8006A8B4", "func_80071148", "func_80075500",
    "func_80075720", "func_80075730", "func_800758F0",
}
# Request values of enum flow_seam in guest/flow_seam.h, frozen here.
SEAMS = {
    "TASK_BEGIN": 0, "SPLIT_WIDE_BEGIN": 1, "SKY_BEGIN": 2, "SKY_END": 3,
    "CAMERA_OVERLAY": 4, "PANEL_BEGIN": 5, "PANEL_END": 6, "RACE_RESTART": 7,
}
# Former hooks: (instruction address, request). A hook runs before the
# instruction at its address, on every path that reaches it.
SEAM_HOOKS = [
    (0x80002560, "TASK_BEGIN"), (0x800032B0, "RACE_RESTART"), (0x800044DC, "SPLIT_WIDE_BEGIN"),
    (0x80004DEC, "SKY_BEGIN"), (0x80004E34, "SKY_BEGIN"), (0x80004EA4, "SKY_END"),
    (0x80005114, "CAMERA_OVERLAY"), (0x800051D4, "PANEL_BEGIN"), (0x80005208, "PANEL_END"),
    (0x800052C0, "SKY_BEGIN"), (0x80005308, "SKY_END"), (0x800053F4, "CAMERA_OVERLAY"),
]
# Former field-of-view hooks at the five projection calls; a2 holds the value.
FOV_HOOKS = [0x800041AC, 0x80004248, 0x800042A4, 0x80004300, 0x80004374]
# Former sky decision hook; at holds the slti result.
SKY_HOOK = 0x80004E94


def frozen_hooks():
    hooks = [(pc, "{ extern void flow_reference_seam(uint8_t*, int); "
                  f"flow_reference_seam(rdram, {SEAMS[request]}); }}")
             for pc, request in SEAM_HOOKS]
    hooks += [(pc, "{ extern uint32_t flow_reference_fov(uint8_t*, uint32_t); "
                   "ctx->r6 = (gpr)(int32_t)flow_reference_fov(rdram, (uint32_t)ctx->r6); }")
              for pc in FOV_HOOKS]
    hooks.append((SKY_HOOK, "{ extern uint32_t flow_reference_sky(uint8_t*, uint32_t); "
                            "ctx->r1 = flow_reference_sky(rdram, (uint32_t)ctx->r1); }"))
    return hooks


def build(recompiler, output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom_path = ROOT / "Automobili Lamborghini (USA).z64"
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError("Game-flow oracle requires the verified USA ROM")
    if hashlib.sha256(rom[ROM_OFFSET:ROM_OFFSET + SIZE]).hexdigest() != BODY_SHA256:
        raise ValueError("Game-flow oracle body differs from verified function")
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
    for pc, code in oracle_hooks(frozen_hooks()):
        text += f'[[patches.hook]]\nfunc="{NAME}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    config = output / "flow_reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    definition = f"RECOMP_FUNC void {NAME}("
    assert code.count(definition) == 1
    (output / "flow_reference.c").write_text(
        code.replace(definition, f"RECOMP_FUNC void {NAME}_reference("), encoding="utf-8")


if __name__ == "__main__":
    build(Path(sys.argv[1]).resolve(), sys.argv[2])
