"""Check whole races at 60 and 120 game updates a second, in the real game.

The port drives player one against computer cars on all six circuits, once at the
original's 30 updates and once at each native rate, without a picture:
1. Every race ends: the player finishes, and the race leaves for its results.
2. The countdown lasts as long as in the original, and so does a lap, within a few percent.
3. The lap clock of a time trial agrees with the updates that the lap took.
4. Every rate plays at the speed of the original on a real clock.
Needs a built game and the USA ROM. Results stay in ignored artifacts/. It takes
about ten minutes, because the races run in real time.

    python tools/verify_native_ticks.py
    python tools/verify_native_ticks.py --rates 60 --circuits 1 4
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import re

import compare_physics_rates as field
import run_game_scenario as runner

CIRCUITS = (1, 2, 3, 4, 5, 6)
PLAYER = 1
RACE = 8                # the game state of a running race
# Enough retraces for one lap of each circuit, the finish and the results.
RETRACES = {1: 8400, 2: 8400, 3: 8400, 4: 13000, 5: 13000, 6: 13000}
LEAVES_WITHIN = 180     # updates from the finish to the results; the port presses past the wait
LAP_TOLERANCE = 0.06    # the same driver meets other cars in other places
PACE = 28.0, 30.5       # updates a second; 30 but for loading


def play(exe, name, circuit, ticks, mode, laps):
    """Let the port drive, for the same number of screen retraces at every rate."""
    retraces = RETRACES[circuit]
    artifact = runner.create_artifacts(field.REPO / "artifacts" / "native-ticks", f"{name}-{ticks}")
    path = artifact / "input-scenario.json"
    path.write_text(json.dumps({
        "schema": 1, "name": artifact.name, "headless": True, "warp": f"{circuit}:{laps}:0:1", "warp_mode": mode,
        "max_vis": retraces, "timeout_seconds": retraces // 60 * 3,
        "developer_env": {"LAMBO_AUTOPILOT": "1", "LAMBO_NATIVE_TICK_RATE": str(ticks)},
        "expect": {"max_state_at_least": 8}}), encoding="utf-8")
    scenario = runner.load_scenario(path)
    environment = runner.build_environment(scenario, runner.stage_fixtures(scenario, artifact), artifact)
    trace = artifact / "cars.txt"
    environment.update(LAMBO_CAR_TRACE="1", LAMBO_CAR_TRACE_PATH=str(trace))
    status, output, errors, timed_out = runner.run_process(runner.command_for(exe), environment, field.REPO, retraces // 60 * 3)
    (artifact / "log.txt").write_text(output + errors, encoding="utf-8")
    if timed_out or status:
        raise SystemExit(f"{name} at {ticks} Hz did not finish: exit {status}, see {artifact}")
    with open(trace, encoding="ascii") as lines:
        states = [int(line.split()[3]) for line in lines if line.startswith("F ")]
    # The port also takes the results away and starts another race.
    begin = states.index(RACE)
    first_race = next((i for i, state in enumerate(states[begin:]) if state != RACE), None)
    updates = field.read_trace(trace)[:first_race]
    trace.unlink()      # about 50 MB for each minute of a full field
    return updates, first_race is not None, len(states), output + errors


def race(exe, circuit, ticks):
    """One race of one lap: when the player moves off, finishes and leaves, in updates."""
    updates, left, frames, _ = play(exe, f"race-c{circuit}", circuit, ticks, 2, 1)
    cars = [update[PLAYER] for update in updates if PLAYER in update]
    return {"start": field.first(cars, lambda car: car.speed > 0), "finish": field.first(cars, lambda car: car.racer.finished),
            "left": left, "updates": len(updates), "frames": frames}


def time_trial(exe, ticks):
    """The lap clock and the recorded updates of each lap, from the log of the ghosts."""
    log = play(exe, "time-trial", 1, ticks, 0, 3)[3]
    return [(int(clock), int(updates)) for clock, updates in re.findall(r"lap ticks=(\d+) updates=(\d+)", log)]


def check_all(exe, rates, circuits=CIRCUITS, jobs=7):
    """The failed checks, in words."""
    rates = [30, *rates]
    problems = []

    def check(good, text):
        print(("ok   " if good else "FAIL ") + text)
        if not good:
            problems.append(text)

    with ThreadPoolExecutor(jobs) as pool:
        races = {(circuit, ticks): pool.submit(race, exe, circuit, ticks) for ticks in rates for circuit in circuits}
        trials = {ticks: pool.submit(time_trial, exe, ticks) for ticks in rates}
    for circuit in circuits:
        original = races[circuit, 30].result()
        for ticks in rates:
            result, name = races[circuit, ticks].result(), f"circuit {circuit} at {ticks} Hz"
            if result["finish"] is None:
                check(False, f"{name}: the player did not finish in {result['updates']} updates")
                continue
            lap, before = (each["finish"] - each["start"] for each in (result, original))
            check(result["left"] and result["updates"] - result["finish"] <= LEAVES_WITHIN,
                  f"{name}: finished after {lap / field.UPDATES_PER_SECOND:.2f} s, and left {result['updates'] - result['finish']} updates later")
            if ticks == 30:
                continue
            check(abs(result["start"] - original["start"]) <= 1,
                  f"{name}: the car moves off in update {result['start']}, the original's in {original['start']}")
            check(abs(lap - before) <= LAP_TOLERANCE * before, f"{name}: the lap takes {lap / before - 1:+.1%}")
    # Loading and the menus are in this too. Other work on the computer can slow a game down
    # but not speed it up, so the fastest race tells.
    for ticks in rates:
        pace = max(60 * races[circuit, ticks].result()["frames"] / RETRACES[circuit] for circuit in circuits)
        check(PACE[0] <= pace <= PACE[1], f"{ticks} Hz: {pace:.2f} updates a second at best")
    for ticks in rates:
        laps = trials[ticks].result()
        check(bool(laps) and all(abs(clock - 2 * updates) <= 4 for clock, updates in laps),
              f"time trial at {ticks} Hz: " + (", ".join(f"{clock} sixtieths in {updates} updates" for clock, updates in laps) or "no lap"))
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", help="Path to the built game")
    parser.add_argument("--rates", type=int, nargs="+", choices=(60, 120), default=[60, 120], help="Native rates to check")
    parser.add_argument("--circuits", type=int, nargs="+", choices=CIRCUITS, default=CIRCUITS)
    parser.add_argument("--jobs", type=int, default=7, help="Games to run at once")
    args = parser.parse_args()
    return bool(check_all(runner.find_executable(args.exe, field.REPO), args.rates, args.circuits, args.jobs))


if __name__ == "__main__":
    raise SystemExit(main())
