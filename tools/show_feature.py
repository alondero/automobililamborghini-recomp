"""Run one feature in the built game and collect evidence a reviewer can look at.

    python tools/show_feature.py --list
    python tools/show_feature.py options-menu

Runs the feature's scenario headless, checks its result, and joins the frames it
captured into evidence.png. Needs a build and the USA ROM (see BUILDING.md). The
frames come from the 320x240 software reference renderer, not RT64, so they show
menus, layout and game state but not RT64 graphics settings.
"""
import argparse
from pathlib import Path
import sys

import run_game_scenario

ROOT = Path(__file__).resolve().parents[1]
# name: (what the scenario shows, scenario, where the feature starts, its page)
FEATURES = {
    "options-menu": ("Every port screen under OPTIONS, with settings changed on each",
                     "native-options-walk", ("guest/native_options.c", "src/lambo_native_options.cpp"),
                     "docs/native-options-menu.md"),
    "race": ("A driven time trial on circuit 1", "circuit-1-time-trial-car-0",
             ("guest/game_flow.c", "guest/vehicle_physics.c"), "docs/game-flow-source.md"),
    "engine-audio": ("The procedural engine during a race", "engine-audio-smoke",
                     ("src/lambo_engine_audio_runtime.cpp",), "docs/engine-audio.md"),
    "steering": ("Stick deflections and the logged steering chain", "steering-sweep",
                 ("src/lambo_steering.cpp",), "docs/steering.md"),
}


def contact_sheet(frames, output, columns=3):
    from PIL import Image, ImageDraw
    images = []
    for path in frames:
        with Image.open(path) as image:
            images.append((path, image.convert("RGB")))
    width = max(image.width for _, image in images)
    height = max(image.height for _, image in images) + 14
    columns = min(columns, len(images))
    sheet = Image.new("RGB", (columns * width, -(-len(images) // columns) * height), "black")
    draw = ImageDraw.Draw(sheet)
    for index, (path, image) in enumerate(images):
        x, y = index % columns * width, index // columns * height
        draw.text((x + 2, y + 1), path.name, fill="white")
        sheet.paste(image, (x, y + 14))
    sheet.save(output)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("feature", nargs="?", choices=FEATURES)
    parser.add_argument("--list", action="store_true", help="List features and where their code starts")
    parser.add_argument("--exe", help="Path to the built game")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/features")
    args = parser.parse_args(argv)
    if args.list or not args.feature:
        for name, (summary, _, sources, page) in FEATURES.items():
            print(f"{name}: {summary}\n    code: {', '.join(sources)}\n    docs: {page}")
        return 0
    scenario = ROOT / "scenarios" / f"{FEATURES[args.feature][1]}.json"
    output = args.output.resolve() / args.feature
    before = set(output.glob("*/"))
    command = [str(scenario), "--artifacts-dir", str(output)]
    status = run_game_scenario.main(command + (["--exe", args.exe] if args.exe else []))
    for run in sorted(set(output.glob("*/")) - before):
        frames = sorted(path for path in (run / "capture").glob("*.bmp") if path.stat().st_size)
        if frames:
            contact_sheet(frames, run / "evidence.png")
            print(f"Evidence: {run / 'evidence.png'} ({len(frames)} frames)")
    return status


if __name__ == "__main__":
    sys.exit(main())
