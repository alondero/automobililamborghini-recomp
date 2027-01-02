"""Check in the real game that the replay shows the race as it was, and that watching changes nothing.

Plays circuit 1 without a picture, from a recording of a player, and opens the pause menu in the middle:
1. Every place that the replay shows is one where the car was, to the last bit and in the same order.
2. With slow motion, other cameras, another car and the photo mode in between, the race goes on
   exactly like one where the player only paused for the same time.
Needs a built game and the USA ROM. Results stay in ignored artifacts/. Takes about a minute.

    python tools/verify_replay.py
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import re
import struct

import compare_physics_rates as field
import run_game_scenario as runner

RECORDING = field.REPO / "recordings" / "circuit-1-time-trial-car-0.jsonl"
A, B, Z, START, UP, DOWN, LEFT, RIGHT, L, R = 0x8000, 0x4000, 0x2000, 0x1000, 0x800, 0x400, 0x200, 0x100, 0x20, 0x10
PAUSE_AFTER = 700       # updates of the race


def rows(presses):
    """(updates, buttons, stick x, stick y) as lines of an input recording."""
    return [{"type": "run", "frames": frames, "buttons": buttons, "stick_x": x, "stick_y": y,
             "throttle_analog": False, "throttle": 0, "brake_analog": False, "brake": 0}
            for frames, buttons, x, y in presses]


def press(button, wait=6, hold=3):
    return [(hold, button, 0, 0), (wait, 0, 0, 0)]


def write_race(path, pause, after):
    """The recording with `pause` put in the middle and `after` more updates of it."""
    lines = [json.loads(line) for line in RECORDING.read_text(encoding="utf-8").splitlines()]
    out, left = [lines[0]], PAUSE_AFTER
    for line in lines[1:]:
        if line["type"] != "run":
            continue
        if left is not None and line["frames"] >= left:
            first, rest = dict(line, frames=left), dict(line, frames=line["frames"] - left)
            out += [first] * (left > 0) + rows(pause)
            left, line = None, rest
        elif left is not None:
            left -= line["frames"]
        if left is None:
            line = dict(line, frames=min(line["frames"], after))
            after -= line["frames"]
        if line["frames"]:
            out.append(line)
        if after == 0:
            break
    total = sum(line["frames"] for line in out[1:])
    path.write_text("".join(json.dumps(line) + "\n" for line in [*out, {"type": "end", "frames": total}]), encoding="utf-8")


def race(exe, name, pause, mode):
    artifact = runner.create_artifacts(field.REPO / "artifacts" / "replay", name)
    write_race(artifact / "input.jsonl", pause, 500)
    path = artifact / "input-scenario.json"
    path.write_text(json.dumps({
        "schema": 1, "name": artifact.name, "headless": True, "warp": "1:3:0:1", "warp_mode": mode, "max_vis": 20000,
        "graphics": {"race_replay": "On", "modern_vfx": "On"},
        "input": {"replay": "input.jsonl", "start_state": 8, "start_delay": 0, "exit_on_end": True},
        "expect": {"max_state_at_least": 8, "replay_complete": True}}), encoding="utf-8")
    scenario = runner.load_scenario(path)
    environment = runner.build_environment(scenario, runner.stage_fixtures(scenario, artifact), artifact)
    environment.update(LAMBO_CAR_TRACE="1", LAMBO_CAR_TRACE_PATH=str(artifact / "cars.txt"))
    status, output, errors, timed_out = runner.run_process(runner.command_for(exe), environment, field.REPO, 240)
    log = output + errors
    (artifact / "log.txt").write_text(log, encoding="utf-8")
    if timed_out or status:
        raise SystemExit(f"{name} did not finish: exit {status}, see {artifact}")
    with open(artifact / "cars.txt", encoding="ascii") as trace:
        updates = []
        for line in trace:
            if line.startswith("F "):
                updates.append([])
            elif line.startswith("R "):
                updates[-1].append(line)
    shown = [(float(time), int(car), camera, int(kind), at) for time, car, camera, kind, at in
             re.findall(r"shown time=([\d.]+) car=(\d+) camera=(\w+) mode=(\d) at=([\da-f,]+)", log)]
    return {"log": log, "updates": updates, "cars": field.read_trace(artifact / "cars.txt"), "shown": shown, "artifact": artifact}


def race_of(result):
    """The records of every car without the three fields that only say how it was last drawn."""
    def plain(line):
        words = line.split()
        record, racer = words.index("rec") + 1, words.index("ai") + 1 if "ai" in words else None
        whole = words[record]
        words[record] = whole[:0x56 * 2] + whole[0x58 * 2:0xb8 * 2] + whole[0xba * 2:]  # matrix and light_slot
        if racer:
            words[racer] = words[racer][:0x26 * 2] + words[racer][0x28 * 2:]        # last_sector, of the camera
        return words
    return [[plain(line) for line in update] for update in result["updates"]]


def find(places, part):
    return next((i for i in range(len(places) - len(part) + 1) if places[i:i + len(part)] == part), None)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", help="The game to run; found in build/ by default")
    exe = runner.find_executable(parser.parse_args().exe, field.REPO)
    failures = []

    def check(condition, message):
        print(("ok    " if condition else "FAIL  ") + message)
        if not condition:
            failures.append(message)

    # CONTINUE is the first entry, so up goes to the last ones: leaving, the photo mode, the replay.
    # The menu remembers the replay, and the photo mode is below it.
    up = press(UP)
    to_replay = [*up, *up, *up, *press(A)]
    watch = [*to_replay, (300, 0, 0, 0), *press(DOWN), (40, 0, 0, 0), *press(DOWN), (40, 0, 0, 0), *press(UP), *press(UP),
             *press(R), (30, 0, 0, 0), *press(R), (30, 0, 70, 20), *press(R), (30, 0, 0, 0), *press(L), *press(RIGHT),
             *press(LEFT), *press(Z), (20, 0, 70, 0), (20, 0x8, 0, 0), *press(DOWN), *press(RIGHT, hold=30), *press(Z), *press(B),
             *press(START), *press(B), *press(B)]
    photo = [*press(DOWN), *press(A), (40, 0, 60, 40), (20, L, 0, 0), *press(B)]
    watched = [*press(START, 12), *watch, *photo, *press(DOWN), *press(DOWN), *press(START, 12)]
    updates = sum(row[0] for row in watched)
    paused = [*press(START, 12), (updates - 30, 0, 0, 0), *press(START, 12)]
    jobs = [(f"{name}-{label}", presses, mode) for mode, label in ((0, "trial"), (2, "race"))
            for name, presses in (("watched", watched), ("paused", paused))]
    with ThreadPoolExecutor(4) as pool:
        trial, trial_paused, full, full_paused = pool.map(lambda job: race(exe, *job), jobs)

    for name, one, other in (("Time Trial", trial, trial_paused), ("A race with a full field", full, full_paused)):
        print(f"{name}:")
        modes = {kind for _, _, _, kind, _ in one["shown"]}
        cameras = {camera for _, _, camera, _, _ in one["shown"]}
        check(modes == {1, 2} and cameras == {"TRACKSIDE", "CHASE", "ORBIT", "HOOD"}, f"the replay, all four cameras and the photo mode were open: {len(one['shown'])} pictures")
        check(race_of(one) == race_of(other), f"all {len(one['updates'])} updates are those of a race that was only paused")
        whole = [at for time, car, _, kind, at in one["shown"] if time == int(time) and car == 0 and kind == 1][:290]
        places = [",".join(struct.pack(">f", value).hex() for value in (update[1].x, update[1].y, update[1].z))
                  for update in one["cars"] if 1 in update]
        check(len(whole) == 290 and find(places, whole) is not None, f"{len(whole)} places in a row are where the car was, to the last bit")
    print("\n" + ("FAILED" if failures else "All checks passed."))
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
