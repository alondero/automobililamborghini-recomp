"""Build the USA menu item renderer ROM oracle, with its callees left to the harness."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]


def build(recompiler, output):
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    rom = ROOT / "Automobili Lamborghini (USA).z64"
    data = rom.read_bytes()
    assert hashlib.sha256(data).hexdigest() == "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"
    assert hashlib.sha256(data[0x42270:0x427d4]).hexdigest() == "709768cfadc355f23640172fc4a4bf8cd62d8f084f4521725a1084d33085b649"
    sections = tomllib.loads((ROOT / "lamborghini.syms.toml").read_text())["section"]
    target = next(f for section in sections for f in section["functions"]
                  if f["name"] == "func_80042270")
    assert target["vram"] == 0x80041670 and target["size"] == 0x564
    callees = {"func_800427D4", "func_8004A25C", "func_8004A9B8",
               "func_8004AC90", "func_8004AFD8", "func_8004DB08"}
    wanted = callees | {"func_80042270"}
    symbol_text = ""
    for section in sections:
        symbol_text += "[[section]]\n"
        for key, value in section.items():
            if key != "functions":
                symbol_text += f"{key}={json.dumps(value)}\n"
        symbol_text += "functions=[\n" + ",\n".join(
            '{name=' + json.dumps(f["name"]) + f',vram={f["vram"]},size={f["size"]}' + '}'
            for f in section["functions"] if f["name"] in wanted) + "\n]\n"
    symbols = output / "symbols.toml"
    symbols.write_text(symbol_text, encoding="utf-8")
    text = "[input]\n" + "\n".join(f"{k}={json.dumps(str(v))}" for k, v in {
        "recomp_include": '#include "lambo_guest_calls.h"',
        "symbols_file_path": symbols.as_posix(), "rom_file_path": rom.as_posix(),
        "output_func_path": output.as_posix(),
    }.items()) + "\nsingle_file_output=true\n[patches]\nignored=" + json.dumps(sorted(callees)) + "\n"
    config = output / "menu_items_reference.toml"
    config.write_text(text, encoding="utf-8")
    subprocess.run([str(recompiler), str(config)], check=True)
    code = (output / ".c").read_text(encoding="utf-8")
    assert code.count("RECOMP_FUNC void func_80042270(") == 1
    (output / "menu_items_reference.c").write_text(
        code.replace("RECOMP_FUNC void func_80042270(", "RECOMP_FUNC void menu_items_reference("),
        encoding="utf-8")


if __name__ == "__main__":
    build(Path(sys.argv[1]).resolve(), sys.argv[2])
