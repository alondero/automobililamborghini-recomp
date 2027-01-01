"""Check in the real game that a ghost drives exactly the lap that was recorded, and touches nothing.

Plays circuit 1 in Time Trial without a picture, from a recording of a player:
1. The lap is saved, and its file holds every place where the car was.
2. A player who stands still sees the ghost drive that lap, update for update.
3. A player who drives the same lap again, right through the ghost, gets the same race as
   without it, to the last bit.
Needs a built game and the USA ROM. Results stay in ignored artifacts/. Takes about two minutes.

    python tools/verify_ghosts.py
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import re
import struct
import zlib

import compare_physics_rates as field
import run_game_scenario as runner

RECORDING = field.REPO / "recordings" / "circuit-1-time-trial-car-0.jsonl"
IDLE = 1500
REALS, WHOLES, INPUTS = 19, 30, 2       # as in src/lambo_pose.h and src/lambo_ghost.cpp
GHOST, PLAYER = 0, 1                    # channels


def read_ghost(data):
    """The lap time and the places of a .ghost file, read without the game's own code."""
    if data[:4] != b"LGHO" or struct.unpack_from("<H", data, 4)[0] != 1:
        raise SystemExit("not a ghost of version 1")
    at = 8 + struct.unpack_from("<H", data, 6)[0]
    header, texts = data[8:at], 0
    for _ in range(2):                  # the game and the course
        texts += 1 + header[texts]
    texts += 6                          # direction, physics rate, game rate and model
    for _ in range(2):                  # the car and the driver
        texts += 1 + header[texts]
    ticks = struct.unpack_from("<I", header, texts)[0]
    count, size, packed, total = struct.unpack_from("<4I", data, at)
    body = zlib.decompress(data[at + 16:at + 16 + packed])
    if zlib.crc32(data[8:at] + data[at + 16:]) != total or len(body) != size:
        raise SystemExit("the ghost is damaged")
    position, columns = 0, []
    for _ in range(REALS + WHOLES + INPUTS):
        last, column = 0, []
        for _ in range(count):
            folded = shift = 0
            while True:
                byte = body[position]
                position += 1
                folded |= (byte & 127) << shift
                shift += 7
                if byte < 128:
                    break
            last = (last + ((folded >> 1) ^ -(folded & 1))) & 0xffffffff
            column.append(last)
        columns.append(column)
    places = [struct.unpack(">3f", struct.pack(">3I", *place)) for place in zip(*columns[:3], strict=True)]
    return ticks, places


def race(exe, name, replay, ghosts=(), setting="Best lap"):
    artifact = runner.create_artifacts(field.REPO / "artifacts" / "ghosts", name)
    if replay is None:
        replay = artifact / "still.jsonl"
        field.write_replay(replay, [(IDLE, 0, 0, 0)])
    path = artifact / "input-scenario.json"
    path.write_text(json.dumps({
        "schema": 1, "name": artifact.name, "headless": True, "warp": "1:3:0:1", "warp_mode": 0, "max_vis": 12000,
        "graphics": {"time_trial_ghost": setting}, "ghosts": [str(ghost) for ghost in ghosts],
        "input": {"replay": str(replay), "start_state": 8, "start_delay": 0, "exit_on_end": True},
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
        lines = [line for line in trace if line.startswith("R ") and line.split()[3] == str(PLAYER)]
    saved = sorted((artifact / "user-config" / "LamborghiniRecomp" / "ghosts").glob("*.ghost"))
    return {"log": log, "cars": field.read_trace(artifact / "cars.txt"), "player": lines,
            "saved": [ghost for ghost in saved if ghost.name not in {given.name for given in ghosts}]}


def places_of(result, channel):
    return [(update[channel].x, update[channel].y, update[channel].z) for update in result["cars"] if channel in update]


def find(places, part):
    """Where `part` starts in `places`, or None."""
    return next((i for i in range(len(places) - len(part) + 1) if places[i] == part[0] and places[i:i + len(part)] == part), None)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", help="The game to run; found in build/ by default")
    args = parser.parse_args()
    exe = runner.find_executable(args.exe, field.REPO)
    failures = []

    def check(condition, message):
        print(("ok    " if condition else "FAIL  ") + message)
        if not condition:
            failures.append(message)

    first = race(exe, "record", RECORDING, setting="Off")
    if len(first["saved"]) != 1:
        raise SystemExit(f"the recording should finish one lap: {first['saved']}")
    ghost = first["saved"][0]
    ticks, places = read_ghost(ghost.read_bytes())
    official = int(re.search(r"\[records\] lap player=1 .* ticks=(\d+)", first["log"]).group(1))
    check(ticks == official, f"the lap time in the file is the official one: {ticks} and {official} ticks")
    check(find(places_of(first, PLAYER), places) is not None, f"the file holds all {len(places)} places of the car, to the last bit")
    check(first["cars"] and not places_of(first, GHOST), "with the setting off no ghost car exists")

    with ThreadPoolExecutor(3) as pool:
        still, alone, through = pool.map(lambda job: race(exe, *job), [
            ("still", None, [ghost]), ("still-alone", None, [], "Off"), ("through", RECORDING, [ghost])])
    # The ghost appears with the first update after the green light; the place before that is the grid.
    driven = places[1:]
    start = find(places_of(still, GHOST), driven)
    check(start is not None, "the ghost drives the lap update for update while the player stands still")
    if start is not None:
        check(places_of(still, GHOST)[start + len(driven) - 1] == places[-1], "and ends at the line, where the car was")
    check(still["player"] == alone["player"], "the player who stands still is the same with and without it")
    own = places_of(through, PLAYER)
    together = find(own, driven)
    # The lap's last place belongs to the next lap's ghost, which starts there.
    inside = len(driven) - 1
    check(together is not None and places_of(through, GHOST)[together:together + inside] == own[together:together + inside],
          f"a second player with the same driving is inside the ghost for {inside} updates, in step with it")
    check(through["player"] == first["player"], f"and every one of {len(first['player'])} records of the car is the same as without it")
    print("\n" + ("FAILED" if failures else "All checks passed."))
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
