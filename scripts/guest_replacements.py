"""List the guest functions that readable source replaces, from decompilation.toml.

decompilation.toml is the only list. Code and tools that need the replaced
functions use this module instead of repeating their names. Run as a script, it
writes the table src/register_overlays.cpp puts back in the base function table.
"""
import argparse
from pathlib import Path
import tomllib

ROOT = Path(__file__).resolve().parents[1]
# The pit handler predates the mod compatibility fixture and has its own tests.
WITHOUT_MOD_FIXTURE = {"func_8006B470"}


def load(name):
    return tomllib.loads((ROOT / name).read_text(encoding="utf-8"))


def replaced_symbols():
    return [entry["symbol"] for entry in load("decompilation.toml")["replacement"]]


def mod_fixture_symbols():
    return [symbol for symbol in replaced_symbols() if symbol not in WITHOUT_MOD_FIXTURE]


def table_entries(replaced, symbols):
    """Pair each replaced function with its original entry address and size."""
    layout = {function["name"]: (function["vram"], function["size"])
              for section in symbols["section"] for function in section["functions"]}
    missing = set(replaced) - layout.keys()
    if missing:
        raise ValueError(f"Replaced functions missing from symbols: {sorted(missing)}")
    return [(name, *layout[name]) for name in replaced]


def render(entries):
    return ("// Generated from decompilation.toml; do not edit.\n"
            'extern "C" {\n'
            + "".join(f"void {name}(uint8_t*, recomp_context*);\n" for name, _, _ in entries)
            + "}\nstatic const FuncEntry guest_replacements[] = {\n"
            + "".join(f"    {{{name}, 0x{vram:08x}u, 0x{size:x}}},\n" for name, vram, size in entries)
            + "};\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(render(table_entries(replaced_symbols(), load("lamborghini.syms.toml"))), encoding="utf-8")


if __name__ == "__main__":
    main()
