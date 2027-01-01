"""Measure how well the computer drivers race, in the real game.

Runs races of 16 cars without a picture and reads the record of every car in every
update. It checks what docs/rivals.md promises for the Fair and Rivals drivers. Needs
a built game and the USA ROM. Results stay in ignored artifacts/. A game runs in real
time, so the whole check takes about half an hour; choose circuits for a shorter one.

    python tools/verify_ai_modes.py
    python tools/verify_ai_modes.py --circuits 1 2 --skills 100
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import statistics

import compare_physics_rates as field
import run_game_scenario as runner

CARS = 16
UPDATES = 3900
PACE_FROM = field.START + 450   # 15 s: the field has left the start
STUCK_FOR, STUCK_BELOW = 450, 2 # updates, and percent of a lap
SKILLS = (60, 85, 100, 115)
NORMAL = 100
MODES = ("Fair", "Rivals")
MOST_SPINS_MORE = 1.1   # times the original drivers' spins
SLOWER_LEADERS = 0.02
# The fastest lap of the same race changes by 4 s with one percent of skill, because one early
# touch changes the whole race. So leaders are three cars, in three races on every circuit.
LEADERS = 3
SAMPLES = (NORMAL - 1, NORMAL, NORMAL + 1)


def measure(updates):
    """Lap times by channel, in seconds, and spins of the computer cars.

    A lap time comes from the distance that a car covers after the start, so a race needs no
    whole lap inside its time, and a car that gets stuck counts with what it lost.
    """
    laps, stuck, spins, cars = {}, [], 0, 0
    for channel in range(field.FIRST_COMPUTER_CHANNEL, field.FIRST_COMPUTER_CHANNEL + CARS):
        if channel not in updates[-1]:
            continue
        cars += 1
        track = [update[channel] for update in updates]
        begin, late, last = track[PACE_FROM], track[-STUCK_FOR], track[-1]
        covered = max(last.racer.progress - begin.racer.progress, 1.0)
        laps[channel] = (len(track) - PACE_FROM) / field.UPDATES_PER_SECOND / covered * 100
        if last.racer.progress - late.racer.progress < STUCK_BELOW:
            stuck.append(f"car {channel} at {last.x:.0f} {last.y:.0f} {last.z:.0f}, {last.speed} km/h, progress {last.racer.progress:.0f}")
        spins += field.count_spins(track, field.START)
    return {"laps": laps, "spins": spins, "cars": cars, "leader": statistics.fmean(sorted(laps.values())[:LEADERS]) if laps else None,
            "order": spread(updates[-1]), "stuck": stuck}


def spread(update):
    """Percent of a lap from the first computer car to the last."""
    progress = [car.racer.progress for channel, car in update.items() if channel >= field.FIRST_COMPUTER_CHANNEL]
    return max(progress) - min(progress)


def race(exe, run):
    name, circuit, level, settings, throttle = run
    rows = [(field.START, 0, 0, 0), (UPDATES - field.START, throttle, 0, 0)]
    return measure(field.drive(exe, f"{name}-c{circuit}-l{level}", 30, rows, True, circuit, settings,
                               folder="ai-modes", laps=30, extra={"LAMBO_WARP_DIFFICULTY": str(level), "LAMBO_RACE_CARS": str(CARS)}))


def runs_for(circuits, skills, modes, levels):
    runs = [("Original", circuit, level, {}, 0) for circuit in circuits for level in levels]
    for mode in modes:
        runs += [(f"{mode}-{skill}", circuit, level, {"ai_pace_mode": mode, "ai_skill": skill}, 0)
                 for circuit in circuits for level in levels for skill in skills]
    if "Fair" in modes:
        runs += [(f"Fair-driving-player-{skill}", circuit, level, {"ai_pace_mode": "Fair", "ai_skill": skill}, 1)
                 for circuit in circuits for level in levels for skill in SAMPLES]
        runs += [(f"Fair-{skill}", circuit, level, {"ai_pace_mode": "Fair", "ai_skill": skill}, 0)
                 for circuit in circuits for level in levels for skill in SAMPLES if skill not in skills]
    return runs


def summary(races):
    """Circuits differ in length, so each one's median counts the same."""
    return {"median": statistics.fmean(statistics.median(one["laps"].values()) for one in races),
            "moving": sum(one["cars"] - len(one["stuck"]) for one in races),
            "cars": sum(one["cars"] for one in races), "spins": sum(one["spins"] for one in races),
            "spread": statistics.fmean(one["order"] for one in races)}


def check(results, circuits, skills, modes, levels):
    failures = []
    for level in levels:
        def rows(name, chosen=circuits, level=level):
            return summary([results[name, circuit, level] for circuit in chosen])
        original = rows("Original")
        for mode in modes:
            medians = [rows(f"{mode}-{skill}")["median"] for skill in skills]
            if any(later >= earlier for earlier, later in zip(medians, medians[1:], strict=False)):
                failures.append(f"level {level}, {mode}: laps do not get faster with skill: {medians}")
            for skill in skills:
                row = rows(f"{mode}-{skill}")
                if skill >= NORMAL and row["moving"] < original["moving"]:
                    failures.append(f"level {level}, {mode} {skill}: {row['moving']} cars still race, {original['moving']} originally")
                if row["spins"] > original["spins"] * MOST_SPINS_MORE + len(circuits):
                    failures.append(f"level {level}, {mode} {skill}: {row['spins']} spins, {original['spins']} originally")
        if "Fair" in modes:
            waiting, driving = (statistics.fmean(results[f"{name}-{skill}", circuit, level]["leader"] for circuit in circuits for skill in SAMPLES)
                                for name in ("Fair", "Fair-driving-player"))
            print(f"level {level}: the leaders need {waiting:.2f} s with a stationary player, {driving:.2f} s with a driving one")
            if waiting > driving * (1 + SLOWER_LEADERS):
                failures.append(f"level {level}: a stationary player slows the leaders")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", help="The game to run; found in build/ by default")
    parser.add_argument("--circuits", type=int, nargs="+", default=[1, 2, 3, 4, 5, 6])
    parser.add_argument("--skills", type=int, nargs="+", default=list(SKILLS))
    parser.add_argument("--modes", nargs="*", choices=MODES, default=list(MODES))
    parser.add_argument("--levels", type=int, nargs="+", default=[0, 1], help="0 is Novice and 1 Expert")
    parser.add_argument("--jobs", type=int, default=12, help="Games to run at once")
    args = parser.parse_args()
    exe = runner.find_executable(args.exe, field.REPO)
    skills = sorted(args.skills)
    runs = runs_for(args.circuits, skills, args.modes, args.levels)
    with ThreadPoolExecutor(args.jobs) as pool:
        measured = pool.map(lambda run: race(exe, run), runs)
        results = {run[:3]: result for run, result in zip(runs, measured, strict=True)}
    for level in args.levels:
        print(f"\n| {('Novice', 'Expert')[level]} | typical lap | cars still racing | spins | first to last, % of a lap |")
        print("| --- | ---: | ---: | ---: | ---: |")
        for name in dict.fromkeys(run[0] for run in runs):
            row = summary([results[name, circuit, level] for circuit in args.circuits])
            print(f"| {name} | {row['median']:.2f} s | {row['moving']} of {row['cars']} | {row['spins']} | {row['spread']:.0f} |")
    for (name, circuit, level), result in results.items():
        for car in result["stuck"]:
            print(f"stuck: {name}, circuit {circuit}, level {level}: {car}")
    failures = check(results, args.circuits, skills, args.modes, args.levels)
    print("\n" + ("\n".join(f"FAIL: {failure}" for failure in failures) or "All checks passed."))
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
