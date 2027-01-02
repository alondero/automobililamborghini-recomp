"""Compare how cars drive at each physics rate or each game rate, in the real game.

Runs the same inputs at 30, 60 and 120 steps a second, or with --native at 30, 60 and 120
game updates a second, and reads the vehicle records 30 times a second. Needs a built
game and the USA ROM. Results are printed as a table and stay in ignored artifacts/.
docs/physics-rate.md and docs/native-tick-rate.md.

    python tools/compare_physics_rates.py
    python tools/compare_physics_rates.py --native
    python tools/compare_physics_rates.py --only field --exe build/lamborghini_modern
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import math
from pathlib import Path
import statistics
import struct

import run_game_scenario as runner

REPO = Path(__file__).resolve().parents[1]
RATES = (30, 60, 120)
A_BUTTON = 0x8000
UPDATES_PER_SECOND = 30
START = 125         # the first update that can drive; the countdown is over by then
# Each row holds (updates, throttle, brake, stick).
MANEUVERS = {
    "launch": [(START, 0, 0, 0), (330, 1, 0, 0)],
    "brake": [(START, 0, 0, 0), (180, 1, 0, 0), (120, 0, 1, 0)],
    "corner": [(START, 0, 0, 0), (120, 1, 0, 0), (17, 1, 0, 40)],
    "wall": [(START, 0, 0, 0), (120, 1, 0, 0), (12, 1, 0, 30), (120, 1, 0, 0)],
}
FIELD_UPDATES = 3300
FIRST_COMPUTER_CHANNEL = 5
SPIN = 45       # degrees between where a car points and where it goes


def write_replay(path, rows):
    lines = [{"type": "header", "format": "lambo-input-trace", "version": 1, "clock": "game-dispatch", "ports": 1}]
    for frames, throttle, brake, stick in rows:
        lines.append({"type": "run", "frames": frames, "buttons": 0, "stick_x": stick, "stick_y": 0,
                      "throttle_analog": True, "throttle": round(throttle * 0xffff),
                      "brake_analog": True, "brake": round(brake * 0xffff)})
    lines.append({"type": "end", "frames": sum(row[0] for row in rows)})
    path.write_text("".join(json.dumps(line) + "\n" for line in lines), encoding="utf-8")


class Car:
    """One vehicle record of one update; offsets are in guest/race_records.h."""

    def __init__(self, record):
        def real(offset):
            return struct.unpack_from(">f", record, offset)[0]
        self.x, self.y, self.z = real(0x14), real(0x18), real(0x1c)
        self.facing = real(0x40), real(0x44)
        self.yaw = math.atan2(real(0x64), real(0x68))
        self.velocity = real(0x6c), real(0x74)
        self.speed = struct.unpack_from(">i", record, 0x90)[0]
        self.gear = struct.unpack_from(">h", record, 0xa8)[0]
        self.pace = math.hypot(*self.velocity)
        self.travel = struct.unpack_from(">4h", record, 0xe8)


class Racer:
    """One racer record of one update; offsets are in guest/race_records.h."""

    def __init__(self, record):
        self.lap = struct.unpack_from(">h", record, 0x08)[0]
        self.finished = struct.unpack_from(">h", record, 0x02)[0] == 1
        self.rank = struct.unpack_from(">h", record, 0x04)[0]
        self.across = struct.unpack_from(">f", record, 0x18)[0]
        self.progress = struct.unpack_from(">f", record, 0x20)[0]
        self.grid_rank = struct.unpack_from(">h", record, 0x36)[0]
        self.pace = struct.unpack_from(">f", record, 0x38)[0]


def read_trace(path):
    """The cars of each race update, by channel."""
    updates = []
    with open(path, encoding="ascii") as trace:
        for line in trace:
            words = line.split()
            if words[0] == "F":
                if words[3] == "8":
                    updates.append({})
            elif words[0] == "R":
                car = Car(bytes.fromhex(words[words.index("rec") + 1]))
                if "ai" in words:
                    car.racer = Racer(bytes.fromhex(words[words.index("ai") + 1]))
                updates[-1][int(words[3])] = car
    return updates


def drive(exe, name, rate, rows, field, circuit=1, settings=None, folder="physics-rates", laps=3,
          extra=None, ticks=30):
    """Play one race with these inputs and settings (graphics.json keys), and read its cars."""
    artifact = runner.create_artifacts(REPO / "artifacts" / folder, f"{name}-{rate}-{ticks}")
    write_replay(artifact / "input.jsonl", rows)
    scenario_path = artifact / "input-scenario.json"
    scenario_path.write_text(json.dumps({
        "schema": 1, "name": artifact.name, "headless": True, "warp": f"{circuit}:{laps}:0:1", "graphics": settings or {},
        "warp_mode": 2 if field else 0, "max_vis": max(9000, 6 * sum(row[0] for row in rows)),
        "input": {"replay": "input.jsonl", "start_state": 8, "start_delay": 0, "exit_on_end": True},
        "expect": {"max_state_at_least": 8, "replay_complete": True}}), encoding="utf-8")
    scenario = runner.load_scenario(scenario_path)
    environment = runner.build_environment(scenario, runner.stage_fixtures(scenario, artifact), artifact)
    environment.update(LAMBO_PHYSICS_RATE=str(rate), LAMBO_NATIVE_TICK_RATE=str(ticks), LAMBO_CAR_TRACE="1",
                       LAMBO_CAR_TRACE_PATH=str(artifact / "cars.txt"), **(extra or {}))
    status, output, errors, timed_out = runner.run_process(
        runner.command_for(exe), environment, REPO, 60 + sum(row[0] for row in rows) / UPDATES_PER_SECOND * 3)
    (artifact / "log.txt").write_text(output + errors, encoding="utf-8")
    result = runner.load_native_result(artifact / "harness-result.json")
    if timed_out or status or not result.get("replay", {}).get("complete"):
        raise SystemExit(f"{name} at {max(rate, ticks)} Hz did not finish: exit {status}, see {artifact}")
    updates = read_trace(artifact / "cars.txt")
    (artifact / "cars.txt").unlink()     # about 50 MB for each minute of a full field
    return updates


def seconds(updates):
    return "-" if updates is None else f"{updates / UPDATES_PER_SECOND:.2f}"


def first(values, wanted):
    return next((i for i, value in enumerate(values) if wanted(value)), None)


def launch(updates):
    cars = [update[1] for update in updates[START:]]
    out = {f"seconds to {speed}": seconds(first(cars, lambda car, s=speed: car.speed >= s))
           for speed in (50, 100, 150)}
    for gear in (2, 3, 4):
        out[f"seconds to gear {gear}"] = seconds(first(cars, lambda car, g=gear: car.gear >= g))
    out["speed after 5 s"] = cars[150].speed
    out["distance after 5 s"] = f"{math.hypot(cars[150].x - cars[0].x, cars[150].z - cars[0].z):.0f}"
    return out


def brake(updates):
    cars = [update[1] for update in updates[START + 180:]]
    stop = first(cars, lambda car: car.speed == 0)
    end = cars[stop] if stop is not None else cars[-1]
    return {"speed at the brakes": cars[0].speed, "seconds to stop": seconds(stop),
            "stopping distance": f"{math.hypot(end.x - cars[0].x, end.z - cars[0].z):.0f}"}


def corner(updates):
    cars = [update[1] for update in updates[START + 120:]]
    # Settled in the turn, and before the car reaches the wall.
    window = cars[8:17]
    return {"speed at turn-in": cars[0].speed,
            "yaw rate, degrees a second": f"{math.degrees(sum(car.yaw for car in window) / len(window)) * 30:.1f}",
            "sideways acceleration, units/update2":
                f"{sum(abs(car.yaw) * car.pace for car in window) / len(window):.2f}",
            "speed at the end": cars[16].speed}


def wall(updates):
    cars = [update[1] for update in updates[START + 120:]]
    change = [math.hypot(b.velocity[0] - a.velocity[0], b.velocity[1] - a.velocity[1])
              for a, b in zip(cars, cars[1:], strict=False)]
    hit = first(change, lambda value: value > 12)
    if hit is None:
        return {"seconds to the wall": "-"}
    after = cars[min(hit + 10, len(cars) - 1)]
    return {"seconds to the wall": seconds(hit), "speed before": cars[hit].speed,
            "speed 10 updates later": after.speed, "velocity change at the hit": f"{change[hit]:.1f}"}


def passes(track, gate):
    """Updates at which a car crosses the line through its place at `gate`."""
    origin = track[gate]
    along = [value / max(origin.pace, 1e-6) for value in origin.velocity]
    ahead = [(car.x - origin.x) * along[0] + (car.z - origin.z) * along[1] for car in track]
    close = [math.hypot(car.x - origin.x, car.z - origin.z) < 1500 for car in track]
    return [i + ahead[i] / (ahead[i] - ahead[i + 1]) for i in range(gate + 200, len(track) - 1)
            if ahead[i] < 0 <= ahead[i + 1] and close[i]]


def drift_angles(track):
    """Degrees between where a car points and where it goes, in each update."""
    return [math.degrees(math.atan2(abs(car.velocity[0] * car.facing[1] - car.velocity[1] * car.facing[0]),
                                    car.velocity[0] * car.facing[0] + car.velocity[1] * car.facing[1]))
            if car.pace > 30 else 0.0 for car in track]


def spin_starts(drift, gate):
    return [i for i in range(gate, len(drift)) if drift[i] > SPIN and drift[i - 1] <= SPIN]


def count_spins(track, gate):
    spun = spin_starts(drift_angles(track), gate)
    return sum(1 for n, i in enumerate(spun) if n == 0 or i - spun[n - 1] > 60)


def field(races):
    """Laps of the computer cars, which steer themselves at every rate."""
    laps, clean, speeds, drifts, spins = {}, {}, [], [], 0
    gate = START + 600
    for circuit, updates in races.items():
        for channel in range(FIRST_COMPUTER_CHANNEL, FIRST_COMPUTER_CHANNEL + 6):
            if channel not in updates[gate]:
                continue
            track = [update[channel] for update in updates]
            drift = drift_angles(track)
            speeds.append(sum(car.speed for car in track[gate:]) / (len(track) - gate))
            drifts += drift[gate:]
            spun = spin_starts(drift, gate)
            spins += count_spins(track, gate)
            crossing = passes(track, gate)
            if crossing:
                lap = (crossing[0] - gate) / UPDATES_PER_SECOND
                laps[circuit, channel] = lap
                if not any(gate <= i <= crossing[0] for i in spun):
                    clean[circuit, channel] = lap
    drifts.sort()
    return {"laps": laps, "clean": clean, "table": {
        "cars that finished a lap": f"{len(laps)} of {len(speeds)}",
        "spins": spins,
        "mean speed": f"{sum(speeds) / len(speeds):.1f}",
        "drift angle, median": f"{drifts[len(drifts) // 2]:.2f}",
        "drift angle, 95th percentile": f"{drifts[len(drifts) * 95 // 100]:.2f}"}}


def lap_rows(results):
    """Lap times of the cars that finished at every rate, so each mean is of the same cars."""
    rows = {}
    for kind, name in (("laps", "all"), ("clean", "without a spin")):
        shared = sorted(set.intersection(*(set(result[kind]) for result in results)))
        rows[f"cars compared, {name}"] = [len(shared)] * len(results)
        for label, pick in (("mean", statistics.fmean), ("median", statistics.median)):
            rows[f"{label} lap, seconds, {name}"] = [
                f"{pick(result[kind][key] for key in shared):.2f}" if shared else "-" for result in results]
    return rows


MEASURES = {"launch": launch, "brake": brake, "corner": corner, "wall": wall, "field": field}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", help="The game to run; found in build/ by default")
    parser.add_argument("--only", choices=MEASURES, action="append", help="Run only this test; may be repeated")
    parser.add_argument("--circuits", type=int, nargs="+", default=[1, 2, 3, 4, 5, 6], help="Circuits of the field test")
    parser.add_argument("--native", action="store_true", help="Compare game rates instead of physics rates")
    parser.add_argument("--jobs", type=int, default=6, help="Games to run at once")
    args = parser.parse_args()
    exe = runner.find_executable(args.exe, REPO)
    names = args.only or list(MEASURES)
    # The long field runs start first.
    runs = [("field", rate, circuit) for circuit in args.circuits for rate in RATES if "field" in names]
    runs += [(name, rate, 1) for name in names if name != "field" for rate in RATES]

    def measure(run):
        name, rate, circuit = run
        rates = {"rate": 30, "ticks": rate} if args.native else {"rate": rate}
        if name == "field":
            return drive(exe, f"field-c{circuit}", rows=[(FIELD_UPDATES, 0, 0, 0)], field=True, circuit=circuit, **rates)
        return MEASURES[name](drive(exe, name, rows=MANEUVERS[name], field=False, **rates))
    with ThreadPoolExecutor(args.jobs) as pool:
        results = dict(zip(runs, pool.map(measure, runs), strict=True))
    for name in names:
        if name == "field":
            by_rate = [field({circuit: results["field", rate, circuit] for circuit in args.circuits}) for rate in RATES]
            rows = {key: [result["table"][key] for result in by_rate] for key in by_rate[0]["table"]}
            rows.update(lap_rows(by_rate))
        else:
            tables = [results[name, rate, 1] for rate in RATES]
            rows = {key: [table.get(key, "-") for table in tables] for key in tables[0]}
        print(f"\n| {name} | " + " | ".join(f"{rate} Hz" for rate in RATES) + " |")
        print("| --- |" + " ---: |" * len(RATES))
        for key, values in rows.items():
            print(f"| {key} | " + " | ".join(map(str, values)) + " |")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
