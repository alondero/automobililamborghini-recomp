"""Build a USA ROM oracle for one of the race-core replacements.

Usage: build_race_core_reference.py NAME RECOMPILER OUTPUT

The oracle is generated independently from the production recompile config.
Shared inputs are the port's race-table relocations. The hooks and patched
immediates each body had in production before it became guest source are frozen
below, so the comparison covers its host seams too.

Every conditional branch of the generated reference reports its outcome, so a
parity harness can prove which outcomes of the original its fixtures reach.
Generated ROM code stays in the build directory.
"""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from race_field_patches import ROM_SHA256, references  # noqa: E402


def scale(register, kind="scale"):
    return (f"{{ extern unsigned int lambo_camera_{kind}_bits(unsigned int, uint8_t*); "
            f"ctx->{register}.u32l = lambo_camera_{kind}_bits((uint32_t)ctx->{register}.u32l, rdram); }}")


def call(name, context=False):
    args, values = ("uint8_t*, recomp_context*", "rdram, ctx") if context else ("uint8_t*", "rdram")
    return f"{{ extern void {name}({args}); {name}({values}); }}"


BODIES = {
    "func_8002622C": {
        "vram": 0x8002562C, "size": 0x1E50, "relocations": 105,
        "sha256": "281682055d5314a1bb57b2641dbd1efc0bcbf47156d67706994bf751a596f027",
        "callees": ["func_80010ED4", "func_80014100", "func_80014D50", "func_800170C4", "func_8001EC1C",
                    "func_80037BC0", "func_80066F84", "func_800671F8", "func_80067328"],
    },
    "func_8002AE94": {
        "vram": 0x8002A294, "size": 0x24E8, "relocations": 102,
        "sha256": "691e50ab66ce44b47af5c362af3670c50bfb51695497b6901a7c74a613e32abe",
        "callees": ["func_8002A228", "func_8005482C", "func_80066F84", "func_8006AB20", "func_80075720",
                    "func_80075730", "func_800758F0"],
    },
    "func_8005AC84": {
        "vram": 0x8005A084, "size": 0x39DC, "relocations": 106,
        "sha256": "dad9f591ba4dcc852f8be93291ab46c1a844b730303d8e557b95dc4bcf69db73",
        "callees": ["func_80037780", "func_8005A7B0", "func_80066F84", "func_80075720", "func_80075730",
                    "func_800758F0"],
    },
    "func_80032450": {
        "vram": 0x80031850, "size": 0x4404, "relocations": 244,
        "sha256": "1be71280e2f9a7d5ea8c3de8ec3fa55bef9913a1ec84ea2915d1c31ffbc85fd7",
        "callees": ["func_80014100", "func_80014390", "func_80037780", "func_80037F5C", "func_8005A7B0",
                    "func_80066F84", "func_80075720", "func_80075730", "func_800758F0", "func_80076338"],
        "hooks": {
            0x80031E80: scale("f6"), 0x800320E4: scale("f6"), 0x80032124: scale("f16"),
            0x800321F8: scale("f18"), 0x80032708: scale("f6"), 0x80033E5C: scale("f16"),
            0x80033ED8: scale("f16"), 0x80034A08: scale("f4", "height"),
            0x80035C40: call("lambo_rt_probe_sun_art"),
        },
    },
    "boot_pad_apply_calibration": {
        "vram": 0x80005A24, "size": 0x27E4, "relocations": 96,
        "sha256": "59036992e1ab5da1ec6b792d0e9e9aedc34e471ec2a7912129b7d441b4b5dd24",
        "callees": ["func_8000637C", "func_80008E08", "func_80011710", "func_80011F70", "func_80013328",
                    "func_80014390", "func_80015044", "func_80065710", "func_80066F84", "func_800670BC",
                    "func_800674C0", "func_80067630", "func_80067658", "func_800676B4", "func_80068390",
                    "func_80075730", "func_800758F0", "func_80075C30", "func_80075C60"],
        # Table loops cover the port's 16-car field: slt immediates 9, 9, 16.
        "instructions": {0x80005DCC: 0x29A10011, 0x800067BC: 0x29210011, 0x80006FAC: 0x29A10011},
        "hooks": {
            0x80005A24: call("lambo_field_prepare"),
            0x80005AE0: call("lambo_field_count"), 0x80005C94: call("lambo_field_count"),
            0x80005D78: call("lambo_field_count"),
            0x80006094: "{ extern void lambo_track_patch_on_track_loaded(uint8_t*); "
                        "lambo_track_patch_on_track_loaded(rdram); "
                        "extern void lambo_wdc_on_track_loaded(uint8_t*); lambo_wdc_on_track_loaded(rdram); "
                        "extern void lambo_rain_invalidate(void); lambo_rain_invalidate(); }",
            0x8000700C: call("lambo_field_grid_begin"),
            0x80007048: call("lambo_field_grid_slot", context=True),
            0x8000709C: call("lambo_field_grid_slot", context=True),
            0x80007CF4: scale("f18"), 0x80007D4C: scale("f4"),
            0x80007D8C: call("lambo_field_grid_end"),
        },
    },
}

BRANCH = re.compile(r"^(    // 0x(8[0-9A-F]{7}): b[a-z0-9]+ .*\n)    if \((.*)\) \{$", re.MULTILINE)


def instrument(code):
    """Report the address and outcome of every conditional branch."""
    addresses = []

    def replace(match):
        addresses.append(int(match[2], 16))
        return f"{match[1]}    if (reference_branch({len(addresses) - 1}, ({match[3]}) != 0)) {{"

    code = BRANCH.sub(replace, code)
    assert addresses and len(set(addresses)) == len(addresses)
    table = ", ".join(f"0x{address:08X}u" for address in addresses)
    return ("extern int reference_branch(int, int);\n"
            f"const unsigned int reference_branches[] = {{{table}}};\n"
            f"const int reference_branch_count = {len(addresses)};\n"), code


def build(name, recompiler, output):
    body = BODIES[name]
    vram, size = body["vram"], body["size"]
    offset = vram - 0x80000000 + 0xC00
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom_path = ROOT / "Automobili Lamborghini (USA).z64"
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        raise ValueError(f"{name} oracle requires the verified USA ROM")
    if hashlib.sha256(rom[offset:offset + size]).hexdigest() != body["sha256"]:
        raise ValueError(f"{name} oracle body differs from the verified function")
    # A recorded size that drops the final delay slot still decodes, so require
    # the return and its delay slot, followed by nothing but alignment words.
    words = struct.unpack_from(f">{size // 4}I", rom, offset)
    end = max(i for i, word in enumerate(words) if word == 0x03E00008) + 2
    if end > len(words) or any(words[end:]):
        raise ValueError(f"{name} oracle range does not end with its return")
    sections = tomllib.loads((ROOT / "lamborghini.syms.toml").read_text(encoding="utf-8"))["section"]
    target = next(f for s in sections for f in s["functions"] if f["name"] == name)
    assert target["vram"] == vram and target["size"] == size
    callees = set(body["callees"])
    text = ""
    for section in sections:
        text += "[[section]]\n"
        for key, value in section.items():
            if key != "functions":
                text += f"{key}={json.dumps(value)}\n"
        selected = [f for f in section["functions"] if f["name"] == name or f["name"] in callees]
        callees -= {f["name"] for f in selected}
        text += "functions=[\n" + ",\n".join(
            "{name=" + json.dumps(f["name"]) + f',vram={f["vram"]},size={f["size"]}' + "}"
            for f in selected) + "\n]\n"
    assert not callees, f"Unknown callees: {sorted(callees)}"
    symbols = output / "symbols.toml"
    symbols.write_text(text, encoding="utf-8")
    text = "[input]\n" + "\n".join(f"{k}={json.dumps(str(v))}" for k, v in {
        "recomp_include": '#include "lambo_guest_calls.h"',
        "symbols_file_path": symbols.as_posix(),
        "rom_file_path": rom_path.as_posix(),
        "output_func_path": output.as_posix(),
    }.items()) + "\nsingle_file_output=true\n[patches]\nignored=" + json.dumps(sorted(body["callees"])) + "\n"
    relocation = references(rom, [(name, vram, size)])
    assert len(relocation) == body["relocations"]
    instructions = {pc: 0 for _, pc, _, _ in relocation} | body.get("instructions", {})
    hooks = [(pc, code) for _, pc, _, code in relocation] + list(body.get("hooks", {}).items())
    assert len(instructions) == len(relocation) + len(body.get("instructions", {}))
    for pc, value in instructions.items():
        text += f'[[patches.instruction]]\nfunc="{name}"\nvram={pc}\nvalue={value}\n'
    for pc, code in hooks:
        text += f'[[patches.hook]]\nfunc="{name}"\nbefore_vram={pc}\ntext={json.dumps(code)}\n'
    config = output / "reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    definition = f"RECOMP_FUNC void {name}("
    assert code.count(definition) == 1
    header, code = instrument(code.replace(definition, f"RECOMP_FUNC void {name}_reference("))
    (output / "reference.c").write_text(header + code, encoding="utf-8")


if __name__ == "__main__":
    build(sys.argv[1], Path(sys.argv[2]).resolve(), sys.argv[3])
