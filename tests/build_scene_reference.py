"""Build the complete USA scene-builder ROM oracle.

The oracle is generated independently from the production recompile config.
Only the port's race-table relocations are shared. Frozen test hooks stand at
the twenty sites where the port used to hook the generated body, so the oracle
reports the same ordered seam calls the guest source makes; they are never
linked into the game. Generated ROM code stays in the build directory.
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

NAME = "func_8000A6C0"
BODY_SHA256 = "bd94f73e351b3bf85ed892058764d1bd137e0875c2936c2f402c73383373c511"
VRAM = 0x80009AC0
ROM_OFFSET = 0xA6C0
SIZE = 0x49A8
CALLEES = {"func_80045BDC", "func_80075278", "func_80075720", "func_80076024"}
RELOCATIONS = 88

FLAGS = "MEM_H(0, (gpr)(int32_t)0x80098830)"
SCRATCH = "MEM_H(0, (gpr)(int32_t)0x800986E8)"
DISTANCE = "MEM_H(0, (gpr)(int32_t)0x80098720)"
# (address, statement). Registers are the ones live at each original site:
# r1 $at, r10 $t2, r11 $t3, r12 $t4, r13 $t5, r15 $t7, r24 $t8, r25 $t9.
SEAMS = (
    (0x80009AC0, "scene_reference_begin(rdram);"),
    (0x80009AF8, "scene_reference_object_begin(rdram, (uint16_t)MEM_H(0x1B2, ctx->r29));"),
    (0x8000C108, f"{DISTANCE} = scene_reference_object_distance(rdram, {DISTANCE});"),
    (0x8000CD3C, "scene_reference_visibility_begin(rdram);"),
    (0x8000CF2C, "scene_reference_road(rdram, (uint32_t)ctx->r10);"),
    (0x8000CFA4, "ctx->r1 = scene_reference_scenery(rdram, (uint32_t)ctx->r1);"),
    (0x8000D05C, "ctx->r11 = (gpr)(int32_t)scene_reference_row_entry(rdram, (int32_t)ctx->r11, (int32_t)ctx->r12);"),
    (0x8000D25C, "ctx->r15 = ADD32(ctx->r15, scene_reference_row_residual(rdram, (uint32_t)ctx->r11, 0));"),
    (0x8000D29C, "ctx->r12 = ADD32(ctx->r12, scene_reference_row_residual(rdram, (uint32_t)ctx->r13, 1));"),
    (0x8000D430, "ctx->r10 = ADD32(ctx->r10, scene_reference_row_residual(rdram, (uint32_t)ctx->r12, 0));"),
    (0x8000D48C, "ctx->r10 = ADD32(ctx->r10, scene_reference_row_residual(rdram, (uint32_t)ctx->r12, 1));"),
    (0x8000D6B0, "if (!ctx->r10) ctx->r10 = scene_reference_near_row(rdram);"),
    (0x8000D7C0, "scene_reference_road(rdram, (uint32_t)ctx->r24);"),
    (0x8000D838, "ctx->r1 = scene_reference_scenery(rdram, (uint32_t)ctx->r1);"),
    (0x8000D8D0, "ctx->r25 = scene_reference_drawn_slot(rdram, (uint32_t)ctx->r25);"),
    (0x8000D908, "ctx->r1 = scene_reference_row_more(rdram, (uint32_t)ctx->r1, (int32_t)ctx->r12);"),
    (0x8000D920, "ctx->r25 = scene_reference_drawn_slot(rdram, (uint32_t)ctx->r25);"),
    (0x8000E310, f"if ({FLAGS} & 4) scene_reference_spray(rdram, (uint16_t){SCRATCH});"),
    (0x8000E400, "scene_reference_object_end(rdram);"),
    (0x8000E440, "scene_reference_end(rdram);"),
)
DECLARATIONS = (
    "extern void scene_reference_begin(uint8_t*); extern void scene_reference_end(uint8_t*); "
    "extern void scene_reference_object_begin(uint8_t*, uint32_t); extern void scene_reference_object_end(uint8_t*); "
    "extern int32_t scene_reference_object_distance(uint8_t*, int32_t); extern void scene_reference_visibility_begin(uint8_t*); "
    "extern void scene_reference_road(uint8_t*, uint32_t); extern uint32_t scene_reference_scenery(uint8_t*, uint32_t); "
    "extern int32_t scene_reference_row_entry(uint8_t*, int32_t, int32_t); "
    "extern uint32_t scene_reference_row_more(uint8_t*, uint32_t, int32_t); "
    "extern int32_t scene_reference_row_residual(uint8_t*, uint32_t, uint32_t); extern uint32_t scene_reference_near_row(uint8_t*); "
    "extern uint32_t scene_reference_drawn_slot(uint8_t*, uint32_t); extern void scene_reference_spray(uint8_t*, uint32_t); ")


def build(recompiler, output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom_path = ROOT / "Automobili Lamborghini (USA).z64"
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError("Scene oracle requires the verified USA ROM")
    if hashlib.sha256(rom[ROM_OFFSET:ROM_OFFSET + SIZE]).hexdigest() != BODY_SHA256:
        raise ValueError("Scene oracle body differs from verified function")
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
    relocated = {pc for _, pc, _, _ in relocation}
    assert not relocated & {pc for pc, _ in SEAMS}
    for _, pc, _, code in relocation:
        text += f'[[patches.instruction]]\nfunc="{NAME}"\nvram={pc}\nvalue=0\n'
        text += f'[[patches.hook]]\nfunc="{NAME}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    for pc, code in oracle_hooks((pc, "{ " + DECLARATIONS + code + " }") for pc, code in SEAMS):
        text += f'[[patches.hook]]\nfunc="{NAME}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    config = output / "scene_reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    definition = f"RECOMP_FUNC void {NAME}("
    assert code.count(definition) == 1
    (output / "scene_reference.c").write_text(
        code.replace(definition, f"RECOMP_FUNC void {NAME}_reference("), encoding="utf-8")


if __name__ == "__main__":
    build(Path(sys.argv[1]).resolve(), sys.argv[2])
