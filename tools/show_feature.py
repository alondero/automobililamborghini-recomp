"""Run one feature in the built game and collect evidence a reviewer can look at.

    python tools/show_feature.py --list
    python tools/show_feature.py options-menu
    python tools/show_feature.py scenarios/circuit-2-time-trial-car-0.json

Runs the feature's scenario, checks its result, and joins the frames it captured
into evidence.png. Look at that image: a passing result does not check text or
layout. Needs a build and the USA ROM (see BUILDING.md).

On Linux the game runs in RT64 on a private virtual display with Mesa's software
Vulkan driver, so no window opens and no GPU is needed. On Windows, --renderer rt64
opens the game's window on your desktop and takes pictures of it. Without that option
there, or with --renderer software, frames come from the 320x240 reference renderer.
That one does not draw menus, text or the HUD.
"""
import argparse
import contextlib
from datetime import datetime
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time

import drive_input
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

SCREEN = (1600, 900)  # the game's default window size
SETTINGS = ("DISPLAY", "WAYLAND_DISPLAY", "SDL_VIDEODRIVER", "VK_DRIVER_FILES")
PACKAGES = "sudo apt-get install -y xvfb mesa-vulkan-drivers"
STEP_LINE = re.compile(r"^\[([\d-]+ [\d:]+)\] \[\w+\] \[steps\] step=(\d+) ")
LOG_LINE = re.compile(r"^\[([\d-]+ [\d:]+)\] \[\w+\] \[(menu|state)\] (.*)")


def read_xwd(data):
    """Decode the framebuffer file Xvfb keeps with -fbdir (24-bit colour, 32 bits per pixel)."""
    from PIL import Image
    fields = struct.unpack(">25I", data[:100])
    size, stride, start = fields[4:6], fields[12], fields[0] + fields[19] * 12
    if fields[1] != 7 or fields[11] != 32:
        raise ValueError("unexpected Xvfb framebuffer format")
    return Image.frombuffer("RGB", size, data[start:start + stride * size[1]], "raw", "BGRX", stride)


@contextlib.contextmanager
def virtual_display(directory):
    """Start Xvfb, point this process's children at it, and yield a function that takes a picture."""
    drivers = [path for root in ("/usr/share/vulkan/icd.d", "/etc/vulkan/icd.d")
               for path in Path(root).glob("lvp_icd*.json")]
    if not shutil.which("Xvfb") or not drivers:
        raise RuntimeError(f"RT64 evidence needs Xvfb and Mesa's software Vulkan driver; run: {PACKAGES}")
    read, write = os.pipe()
    server = subprocess.Popen(
        ["Xvfb", "-displayfd", str(write), "-screen", "0", "{}x{}x24".format(*SCREEN),
         "-fbdir", str(directory), "-nolisten", "tcp"],
        pass_fds=(write,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(write)
    previous = {name: os.environ.get(name) for name in SETTINGS}
    try:
        with os.fdopen(read) as pipe:
            number = pipe.readline().strip()
        if not number:
            raise RuntimeError("Xvfb did not start")
        os.environ.pop("WAYLAND_DISPLAY", None)
        os.environ.update(DISPLAY=f":{number}", SDL_VIDEODRIVER="x11", VK_DRIVER_FILES=str(drivers[0]))
        yield lambda: read_xwd((Path(directory) / "Xvfb_screen0").read_bytes())
    finally:
        for name, value in previous.items():
            os.environ.pop(name, None)
            if value is not None:
                os.environ[name] = value
        server.terminate()
        server.wait()


@contextlib.contextmanager
def desktop_window(_directory):
    """Yield a function that takes a picture of the game's window on the Windows desktop."""
    drive_input.initialize_windows()

    def picture():
        process = run_game_scenario.game_process
        window = drive_input.find_window(process)[0] if process else None
        return drive_input.grab(window) if window else None
    yield picture


def record(picture, directory, stop, interval=0.5):
    """Save a reduced screenshot every interval, named by its wall-clock time."""
    while not stop.wait(interval):
        now = time.time()
        frame = picture()
        if frame is None:
            continue
        frame.resize((frame.width * 3 // 5, frame.height * 3 // 5)).save(
            Path(directory) / f"{now:.3f}.png", compress_level=1)


def intervals(log, screens):
    """Find when the game showed each menu screen, or the race when no screens are asked for.

    The log has whole seconds, so an interval starts one second after its line.
    """
    events = [(datetime.strptime(match[1], "%Y-%m-%d %H:%M:%S").timestamp(), match[2], match[3])
              for match in map(LOG_LINE.match, log.splitlines()) if match]
    found = {}
    if not screens:
        starts = [when for when, kind, text in events if kind == "state" and "state=8 " in text]
        return {"race": (starts[0] + 1, float("inf"))} if starts else {}
    menu = [(when, text) for when, kind, text in events if kind == "menu"]
    for (when, text), (end, _) in zip(menu, [*menu[1:], (float("inf"), "")], strict=True):
        for screen in screens:
            if f"screen={screen} sub={screen} " in text:
                found[f"screen {screen}"] = (when + 1, end)
    return found


def step_intervals(log, holds=()):
    """Find when each entry of the scenario's settings_steps was on screen.

    `holds` has the hold_ms of each entry. With any, only the held pictures count.
    """
    starts = [(datetime.strptime(match[1], "%Y-%m-%d %H:%M:%S").timestamp(), int(match[2]))
              for match in map(STEP_LINE.match, log.splitlines()) if match]
    if any(holds):
        # A held picture is still; the log has whole seconds.
        return {f"step {number}": (when + 1, when + holds[number - 1] / 1000 + 1)
                for when, number in starts if holds[number - 1]}
    ends = [when for when, _ in starts[1:]] + [float("inf")]
    return {f"step {number}": (when + 1, end) for (when, number), end in zip(starts, ends, strict=False)}


def failed_comparisons(comparisons, frames):
    """Measure pairs of captured pictures against the scenario's compare_frames."""
    import numpy
    from PIL import Image
    failures = []

    def load(step, box):
        with Image.open(frames[f"step {step}"]) as image:
            width, height = image.size
            left, top, right, bottom = box
            crop = image.convert("RGB").crop((int(left * width), int(top * height), int(right * width), int(bottom * height)))
            return numpy.asarray(crop, dtype=numpy.int32)

    def detail(picture):
        grey = picture.sum(axis=2)
        return float(numpy.abs(numpy.diff(grey, axis=1)).mean() + numpy.abs(numpy.diff(grey, axis=0)).mean())

    for comparison in comparisons:
        first, second = comparison["steps"]
        if not {f"step {first}", f"step {second}"} <= set(frames):
            failures.append(f"steps {first} and {second} were not both captured")
            continue
        box = comparison.get("box", [0, 0, 1, 1])
        other = comparison.get("second_box", box)
        a, b = load(first, box), load(second, other)
        changed = float((numpy.abs(a - b).max(axis=2) > 2).mean()) if a.shape == b.shape else 1.0
        red = [float(p[..., 0].mean() / max(p[..., 2].mean(), 1)) for p in (a, b)]
        warm = [float(((p[..., 0] > 200) & (p[..., 0] - p[..., 2] > 60) & (p[..., 1] > 90)).mean()) for p in (a, b)]
        measured = {"changed": changed, "detail": detail(b) / max(detail(a), 1e-6), "brighter": float(b.mean() - a.mean()),
                    "warmer": warm[1] - warm[0], "redder": red[1] / max(red[0], 1e-6)}
        text = ", ".join(f"{name} {value:.4f}" for name, value in measured.items())
        where = f"{box}" if other == box else f"{box} -> {other}"
        print(f"Frames {first} -> {second} box {where}: {text}")
        checks = {"identical": lambda _: a.shape == b.shape and bool((a == b).all()),
                  "changed_at_least": lambda limit: changed >= limit, "changed_at_most": lambda limit: changed <= limit,
                  "detail_at_least": lambda limit: measured["detail"] >= limit,
                  "detail_at_most": lambda limit: measured["detail"] <= limit,
                  "warmer_at_least": lambda limit: measured["warmer"] >= limit,
                  "brighter_at_least": lambda limit: measured["brighter"] >= limit,
                  "redder_at_least": lambda limit: measured["redder"] >= limit}
        failures += [f"steps {first} -> {second} box {box}: {name} {comparison[name]} ({text})"
                     for name, check in checks.items() if name in comparison and not check(comparison[name])]
    return failures


def choose(shots, spans, race_frames=6):
    """Pick a settled frame for each menu screen, or frames spread over a race."""
    chosen = []
    for name, (start, end) in spans.items():
        inside = [shot for shot in shots if start <= float(shot.stem) < end]
        if name == "race":
            count = min(race_frames, len(inside))
            chosen += [(f"race {index + 1}", inside[(index + 1) * len(inside) // count - 1])
                       for index in range(count)]
        elif inside:
            # Screens fade out before the game reports the next one.
            settled = [shot for shot in inside if float(shot.stem) < end - 1] or inside
            chosen.append((name, settled[-1]))
    return chosen


def is_blank(path):
    from PIL import Image
    with Image.open(path) as image:
        return all(high - low < 16 for low, high in image.convert("RGB").getextrema())


def rt64_scenario(source, directory):
    """Write the windowed twin of a headless scenario and return its path and menu screens."""
    document = json.loads(source.read_text(encoding="utf-8"))
    document["headless"] = False
    screens = document.pop("capture", {}).get("menu_screens", [])
    document.get("expect", {}).pop("capture", None)
    # The guest clock keeps running while a software driver draws slowly.
    document["max_vis"] = document.get("max_vis", run_game_scenario.DEFAULT_MAX_VIS) * 4
    for section, key in ((document.get("input", {}), "replay"), (document, "state_load")):
        if key in section:
            section[key] = str((source.parent / section[key]).resolve())
    if "ghosts" in document:
        document["ghosts"] = [str((source.parent / ghost).resolve()) for ghost in document["ghosts"]]
    path = Path(directory) / source.name
    path.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")
    return path, screens


def show_rt64(scenario, command, output):
    document = json.loads(scenario.read_text(encoding="utf-8"))
    before = set(output.glob("*/"))
    with tempfile.TemporaryDirectory(prefix="lambo-feature-") as temp:
        shots_directory = Path(temp) / "shots"
        shots_directory.mkdir()
        windowed, screens = rt64_scenario(scenario, temp)
        with (desktop_window if sys.platform == "win32" else virtual_display)(temp) as picture:
            stop = threading.Event()
            recorder = threading.Thread(target=record, args=(picture, shots_directory, stop))
            recorder.start()
            try:
                status = run_game_scenario.main([str(windowed), *command, "--timeout", "600"])
            finally:
                stop.set()
                recorder.join()
        created = sorted(set(output.glob("*/")) - before)
        if not created or not (created[-1] / "stderr.log").is_file():
            return status or 1
        run = created[-1]
        log = (run / "stderr.log").read_text(encoding="utf-8")
        holds = [step.get("hold_ms", 0) for step in document.get("settings_steps", [])]
        spans = step_intervals(log, holds) if document.get("settings_steps") else intervals(log, screens)
        frames = choose(sorted(shots_directory.glob("*.png")), spans)
        (run / "capture").mkdir(exist_ok=True)
        saved = [shutil.copy(shot, run / "capture" / f"{name}.png") for name, shot in frames]
    problems = [f"screen {screen} was not captured" for screen in screens
                if f"screen {screen}" not in dict(frames)]
    problems += [f"{path.name} is blank" for path in saved if is_blank(path)]
    problems += [f"step {number} was not captured" for number in range(1, len(holds) + 1)
                 if (holds[number - 1] or not any(holds)) and f"step {number}" not in dict(frames)]
    problems += failed_comparisons(document.get("compare_frames", []),
                                   {name: run / "capture" / f"{name}.png" for name, _ in frames})
    if not saved:
        problems.append("no frames were captured")
    else:
        contact_sheet(saved, run / "evidence.png", columns=2)
        print(f"Evidence: {run / 'evidence.png'} ({len(saved)} RT64 frames)")
    for problem in problems:
        print(f"FAIL evidence: {problem}")
    return status or bool(problems)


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
    parser.add_argument("feature", nargs="?", help="A listed feature, or the path of any scenario")
    parser.add_argument("--list", action="store_true", help="List features and where their code starts")
    parser.add_argument("--exe", help="Path to the built game")
    parser.add_argument("--renderer", choices=("rt64", "software"),
                        default="rt64" if sys.platform == "linux" else "software")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/features")
    args = parser.parse_args(argv)
    if args.list or not args.feature:
        for name, (summary, _, sources, page) in FEATURES.items():
            print(f"{name}: {summary}\n    code: {', '.join(sources)}\n    docs: {page}")
        return 0
    if args.feature in FEATURES:
        scenario = ROOT / "scenarios" / f"{FEATURES[args.feature][1]}.json"
    else:
        scenario = Path(args.feature).resolve()
        if not scenario.is_file():
            parser.error(f"{args.feature} is neither a scenario file nor one of: {', '.join(FEATURES)}")
    output = args.output.resolve() / Path(args.feature).stem
    command = ["--artifacts-dir", str(output), *(["--exe", args.exe] if args.exe else [])]
    if args.renderer == "rt64":
        try:
            return show_rt64(scenario, command, output)
        except RuntimeError as error:
            print(f"ERROR: {error}", file=sys.stderr)
            return 2
    before = set(output.glob("*/"))
    status = run_game_scenario.main([str(scenario), *command])
    for run in sorted(set(output.glob("*/")) - before):
        frames = sorted(path for path in (run / "capture").glob("*.bmp") if path.stat().st_size)
        if frames:
            contact_sheet(frames, run / "evidence.png")
            print(f"Evidence: {run / 'evidence.png'} ({len(frames)} frames)")
    return status


if __name__ == "__main__":
    sys.exit(main())
