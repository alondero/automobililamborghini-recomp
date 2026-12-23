"""Build the complete USA heads-up display dispatcher ROM oracle.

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

NAME = "func_80050860"
BODY_SHA256 = "c4ddc32132a2b4c3b72ddb47d399db86fc96b6afe5eaec38a076e81877a699a5"
VRAM = 0x8004FC60
ROM_OFFSET = 0x50860
SIZE = 0x3DEC
RELOCATIONS = 103
CALLEES = {
    "func_8004C070", "func_8004CCB4", "func_8004D468", "func_8004DB08", "func_8005464C",
    "func_80054FFC", "func_80056318", "func_800583B8", "func_80058464", "func_80058530",
    "func_80058614", "func_80058770", "func_80058C48", "func_80059564", "func_80059C2C",
    "func_80066F84", "func_800717E0",
}
# Request values of enum hud_anchor in guest/hud_anchor.h, frozen here.
ANCHORS = {
    "SPLIT_WIDE_END": 0, "PIN_LEFT": 1, "PIN_RIGHT": 2, "PIN_RESET": 3, "MINIMAP_PIN": 4,
    "MINIMAP_PIN_2P": 5, "MINIMAP_RESET": 6, "QUAD_TEXT_BEGIN": 7, "QUAD_LEFT": 8,
    "QUAD_RIGHT": 9, "QUAD_QUARTER_LEFT": 10, "QUAD_QUARTER_RIGHT": 11, "QUAD_NONE": 12,
    "QUAD_PANEL_PIN": 13, "QUAD_PANEL_RESET": 14, "QUAD_TEXT_END": 15,
}
# Former presentation hooks: (instruction address, request). A hook runs
# before the instruction at its address, on every path that reaches it.
ANCHOR_HOOKS = [
    (0x8004FC60, "SPLIT_WIDE_END"), (0x8004FF60, "PIN_RIGHT"), (0x8004FF68, "PIN_RESET"),
    (0x8004FF88, "PIN_RIGHT"), (0x8004FF90, "PIN_RESET"), (0x8004FFA0, "PIN_LEFT"),
    (0x8004FFA8, "PIN_RESET"), (0x8004FFF8, "PIN_LEFT"), (0x800501E0, "PIN_RESET"),
    (0x800501F4, "PIN_RIGHT"), (0x8005027C, "PIN_RESET"), (0x80050588, "MINIMAP_PIN"),
    (0x80050590, "MINIMAP_RESET"), (0x80050CC0, "PIN_RIGHT"), (0x80050CD8, "PIN_RESET"),
    (0x80050CE8, "PIN_RIGHT"), (0x80050CF0, "PIN_RESET"), (0x80050D00, "PIN_LEFT"),
    (0x80050D08, "PIN_RESET"), (0x80050DB4, "MINIMAP_PIN_2P"), (0x80050DBC, "MINIMAP_RESET"),
    (0x80050E0C, "PIN_RIGHT"), (0x80050E14, "PIN_RESET"), (0x80050F04, "PIN_RIGHT"),
    (0x80050F1C, "PIN_RESET"), (0x80050F2C, "PIN_RIGHT"), (0x80050F34, "PIN_RESET"),
    (0x80050F44, "PIN_LEFT"), (0x80050F4C, "PIN_RESET"), (0x80050FF8, "MINIMAP_PIN_2P"),
    (0x80051000, "MINIMAP_RESET"), (0x80051050, "PIN_RIGHT"), (0x80051058, "PIN_RESET"),
    (0x800517D0, "QUAD_TEXT_BEGIN"), (0x80051804, "QUAD_RIGHT"), (0x80051838, "QUAD_LEFT"),
    (0x80051880, "QUAD_RIGHT"), (0x80051898, "QUAD_NONE"), (0x80051938, "QUAD_LEFT"),
    (0x800519C8, "QUAD_RIGHT"), (0x80051A58, "QUAD_LEFT"), (0x80051AFC, "QUAD_RIGHT"),
    (0x80051B30, "QUAD_NONE"), (0x80051B70, "QUAD_LEFT"), (0x80051BDC, "QUAD_RIGHT"),
    (0x80051C48, "QUAD_LEFT"), (0x80051CC8, "QUAD_RIGHT"), (0x80051CFC, "QUAD_NONE"),
    (0x80051DB4, "QUAD_LEFT"), (0x80051E3C, "QUAD_RIGHT"), (0x80051EC4, "QUAD_LEFT"),
    (0x80051F60, "QUAD_RIGHT"), (0x80051F78, "QUAD_NONE"), (0x80051F90, "QUAD_LEFT"),
    (0x8005245C, "QUAD_RIGHT"), (0x80052648, "QUAD_LEFT"), (0x80052834, "QUAD_RIGHT"),
    (0x80052A34, "QUAD_NONE"), (0x80052A80, "QUAD_QUARTER_LEFT"), (0x80052AA8, "QUAD_NONE"),
    (0x80052AC0, "QUAD_QUARTER_RIGHT"), (0x80052AE8, "QUAD_NONE"),
    (0x80052B00, "QUAD_QUARTER_LEFT"), (0x80052B28, "QUAD_NONE"),
    (0x80052B54, "QUAD_QUARTER_RIGHT"), (0x80052B7C, "QUAD_NONE"), (0x80052B90, "QUAD_PANEL_PIN"),
    (0x80052BBC, "QUAD_PANEL_RESET"), (0x80052C00, "QUAD_TEXT_END"),
]
# Former blue-strip hooks, after each complete G_DL write; t3 holds the command.
BLUE_STRIP_HOOKS = [0x8004FE78, 0x80051144]
# Former expanded-field place text hooks: (address, register holding the place).
PLACE_TEXT_HOOKS = [(0x800508C8, 14), (0x80050A14, 10)]
WIDE_PLACE = "MEM_H(0x8A, (gpr)(int32_t)0x80902000) >= 10"
PLACE_NUMBER_HOOKS = [0x800508E8, 0x80050A2C]
PLACE_SUFFIX_HOOKS = [0x80050954, 0x80050A98]


def frozen_hooks():
    hooks = [(pc, "{ extern void hud_reference_anchor(uint8_t*, int); "
                  f"hud_reference_anchor(rdram, {ANCHORS[request]}); }}")
             for pc, request in ANCHOR_HOOKS]
    hooks += [(pc, "{ extern void hud_reference_blue_strip(uint8_t*, recomp_context*); "
                   "hud_reference_blue_strip(rdram, ctx); }") for pc in BLUE_STRIP_HOOKS]
    hooks += [(pc, "{ extern void hud_reference_place_text(uint8_t*, int); "
                   f"hud_reference_place_text(rdram, ctx->r{register}); }}")
              for pc, register in PLACE_TEXT_HOOKS]
    hooks += [(pc, f"{{ if ({WIDE_PLACE}) ctx->r5 -= 20; }}") for pc in PLACE_NUMBER_HOOKS]
    hooks += [(pc, f"{{ if ({WIDE_PLACE}) MEM_H(0, (gpr)(int32_t)0x800986F8) += 20; }}")
              for pc in PLACE_SUFFIX_HOOKS]
    return hooks


def build(recompiler, output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom_path = ROOT / "Automobili Lamborghini (USA).z64"
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError("HUD dispatcher oracle requires the verified USA ROM")
    if hashlib.sha256(rom[ROM_OFFSET:ROM_OFFSET + SIZE]).hexdigest() != BODY_SHA256:
        raise ValueError("HUD dispatcher oracle body differs from verified function")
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
    config = output / "hud_reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    definition = f"RECOMP_FUNC void {NAME}("
    assert code.count(definition) == 1
    (output / "hud_reference.c").write_text(
        code.replace(definition, f"RECOMP_FUNC void {NAME}_reference("), encoding="utf-8")


if __name__ == "__main__":
    build(Path(sys.argv[1]).resolve(), sys.argv[2])
