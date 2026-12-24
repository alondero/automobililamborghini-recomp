"""Run short rendered races on a LAMBO_PGO=generate build to record its profile."""
import argparse
import json
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# (warp circuit:laps:car:players, warp mode): every circuit, and 1P, 2P and 4P.
RACES = (("1:3:0:4", 2), ("2:3:5:4", 2), ("3:3:10:2", 1), ("4:3:3:1", 0), ("5:3:7:1", 0), ("6:3:12:2", 1))
# Small, so that software rendering is fast enough to train on too.
GRAPHICS = {"res_option": "Original", "msaa_option": "None", "rr_option": "Original",
            "wm_option": "Windowed", "window_width": 640, "window_height": 480}


def shorten(source, target, updates):
    """Copy the first updates of a recording."""
    left = updates
    lines = []
    for line in source.read_text(encoding="utf-8").splitlines():
        record = json.loads(line)
        if record["type"] == "run":
            if not left:
                continue
            record["frames"] = min(record["frames"], left)
            left -= record["frames"]
        elif record["type"] == "end":
            record["frames"] = updates - left
        lines.append(json.dumps(record, separators=(",", ":"), sort_keys=True))
    target.write_text("\n".join(lines) + "\n", encoding="utf-8")


def train(exe, race, updates, timeout):
    warp, mode = race
    with tempfile.TemporaryDirectory(prefix="lambo-pgo-") as temporary:
        # Everything the game saves goes here, never to the player's own files.
        folder = Path(temporary)
        shorten(ROOT / f"recordings/circuit-{warp[0]}-time-trial-car-0.jsonl", folder / "input.jsonl", updates)
        (folder / "graphics.json").write_text(json.dumps(GRAPHICS), encoding="utf-8")
        environment = {name: value for name, value in os.environ.items() if not name.startswith("LAMBO_")}
        environment.update({
            "LAMBO_WARP": warp, "LAMBO_WARP_MODE": str(mode), "LAMBO_LAUNCHER": "0", "LAMBO_HEADLESS": "0",
            "LAMBO_INPUT_REPLAY": str(folder / "input.jsonl"), "LAMBO_INPUT_START_STATE": "8",
            "LAMBO_INPUT_EXIT_ON_END": "1", "LAMBO_HARNESS_RESULT": str(folder / "result.json"),
            "LAMBO_GRAPHICS_CONFIG": str(folder / "graphics.json"),
            "LAMBO_CONTROLLER_PAK_FILE": str(folder / "controller.mpk"),
            "XDG_CONFIG_HOME": str(folder), "APPDATA": str(folder), "LOCALAPPDATA": str(folder),
            "SDL_AUDIODRIVER": "dummy"})
        try:
            process = subprocess.run([str(exe)], cwd=ROOT, env=environment, timeout=timeout, capture_output=True)
            result = json.loads((folder / "result.json").read_text(encoding="utf-8"))
        except (subprocess.TimeoutExpired, OSError, ValueError) as error:
            return f"{type(error).__name__}: {error}"
        if result["outcome"] != "passed":
            return f"{result['outcome']}: {result.get('reason')}"
        # The game writes its result before the profile, so check that it also exited cleanly.
        if process.returncode:
            lines = process.stderr.decode(errors="replace").splitlines()
            return f"exit code {process.returncode} after the race passed: {lines[-1] if lines else 'no error output'}"
        return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--updates", type=int, default=350, help="game updates per race (30 per second)")
    parser.add_argument("--jobs", type=int, default=1, help="races to run at the same time")
    parser.add_argument("--timeout", type=float, default=300, help="seconds allowed per race")
    args = parser.parse_args()
    exe = args.exe.resolve()
    failed = False
    with ThreadPoolExecutor(args.jobs) as pool:
        for race, error in zip(RACES, pool.map(lambda race: train(exe, race, args.updates, args.timeout), RACES)):
            print(f"{'FAIL' if error else 'ok  '} {race[0]} {error or ''}".rstrip(), flush=True)
            failed |= error is not None
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
