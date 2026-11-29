"""Build the local WDC course NRM from a donor ROM and a stock Circuit 1 capture."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

from build_jp_weather_mod import ROOT, authoring_manifest, compiler_command, host_tool
sys.path.insert(0, str(ROOT))
from tools import track_bundle, track_lab, wdc_courses


def build_data(rom, snapshot, names, output):
    catalog = {c[0]: c for c in wdc_courses.courses(rom)}
    names = list(catalog) if names is None else names
    if len(set(names)) != len(names):
        raise ValueError("Each WDC course may be specified once")
    document = track_lab.extract_document(snapshot)
    memory = track_lab.Rdram(track_lab.read_snapshot(snapshot).rdram)
    document["track_source"] = track_bundle.extract_source(memory, document)
    arrays = {}
    declarations = []
    entries = []

    def array(data):
        if data not in arrays:
            symbol = f"data_{len(arrays)}"
            arrays[data] = symbol
            rows = [",".join(map(str, data[i:i + 32])) for i in range(0, len(data), 32)]
            declarations.append(f"static const unsigned char {symbol}[] = {{\n" +
                                ",\n".join(rows) + "\n};")
        return arrays[data]

    for index, name in enumerate(names):
        if name not in catalog:
            raise ValueError(f"Unknown WDC course {name!r}. Available: {', '.join(catalog)}")
        points = wdc_courses.course_path(rom, catalog[name])
        route = wdc_courses.Route(points, wdc_courses.RoadMesh(rom, catalog[name]))
        doc = track_bundle.new_course(document, route, name, standalone=True)
        changes = []
        for b in sorted(doc["track_source"]["blocks"], key=lambda b: (b["kind"], b["index"])):
            before = bytes.fromhex(b["before_hex"])
            after = bytes.fromhex(b["after_hex"])
            if b["kind"] == 0:
                after = b"".join(struct.pack(">h", -1 if v is None else v)
                                 for row in doc["visibility"]["rows"] for v in row)
            if after == before:
                continue
            # Keep the complete baseline check. Most of the shared vertex
            # allocation is an untouched tail common to every layout.
            size = len(after)
            if b["kind"] != 9:
                while after[size - 1] == before[size - 1]:
                    size -= 1
            changes.append("{(unsigned char *)%#x, %d, %d, %s, %s}" %
                           (b["address"], len(after), size, array(before), array(after[:size])))
        declarations.append(f"static const struct edit edits_{index}[] = {{\n" +
                            ",\n".join(changes) + "\n};")
        entries.append(f'{{{json.dumps(name.upper())}, edits_{index}, {len(changes)}}}')
    declarations.append("static const struct course courses[] = {\n" + ",\n".join(entries) + "\n};")
    declarations.append(f'#define COURSES {len(entries)}')
    declarations.append(f'#define STOCK_CONTEXT {document["provenance"]["active_context"]}u')
    output.write_text("\n".join(declarations), encoding="ascii")
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--snapshot", required=True, type=Path)
    parser.add_argument("--course", action="append", help="repeat to set carousel order")
    parser.add_argument("--clang", default="clang")
    parser.add_argument("--wsl-distro")
    parser.add_argument("--linker", default="ld.lld")
    parser.add_argument("--mod-tool", required=True)
    parser.add_argument("--output", type=Path, default=ROOT / "build/wdc-tracks")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    mod = ROOT / "mods/wdc_tracks"
    names = build_data(args.rom.read_bytes(), args.snapshot, args.course, output / "courses.inc")
    source = output / "tracks.c"
    shutil.copyfile(mod / "tracks.c", source)
    obj, elf = output / "tracks.o", output / "tracks.elf"
    compiler = args.clang if args.wsl_distro else host_tool(args.clang)
    subprocess.run(compiler_command(compiler, source, obj, args.wsl_distro), check=True)
    subprocess.run([host_tool(args.linker), "-nostdlib", "-T", str(ROOT / "mods/jp_weather/mod.ld"),
                    "--emit-relocs", "--unresolved-symbols=ignore-all", "-e", "0",
                    "--no-nmagic", "--gc-sections", str(obj), "-o", str(elf)], check=True)
    manifest = output / "build-mod.toml"
    template = (mod / "mod.toml").read_text().replace('options = ["Circuit 1"]',
        "options = " + json.dumps(["Circuit 1", *names]))
    manifest.write_text(authoring_manifest(template, elf,
                        ROOT / "lamborghini.syms.toml"), encoding="utf-8")
    subprocess.run([host_tool(args.mod_tool), str(manifest), str(output)], check=True)
    print(output / "lambo_wdc_tracks.nrm")


if __name__ == "__main__":
    main()
