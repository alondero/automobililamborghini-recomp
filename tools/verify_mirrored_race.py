"""Check a mirrored race against the same race the normal way round, in the real game.

Both races get the same recorded right turn. Across the track data the car must go to the
other side, on the screen the world must be reversed, and the race display must not be.
Needs a built game, the USA ROM and a desktop for the pictures; it takes about a minute.

    python tools/verify_mirrored_race.py
    python tools/verify_mirrored_race.py --no-pictures
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import math

import compare_physics_rates as field
import run_game_scenario as runner
import show_feature

SCENARIO = field.REPO / "scenarios/mirrored-race.json"
CIRCUIT = 3
STRAIGHT, TURN = 60, 40     # updates
STICK = 40
MODES = ("Off", "On")
STYLES = ("Modern", "Original")
# Where the displays have text on the grid, as shares of the picture: left, top, right, bottom.
TEXT = {"Modern": [(0.02, 0.03, 0.165, 0.13), (0.87, 0.68, 0.95, 0.94)],
        "Original": [(0.03, 0.07, 0.155, 0.22), (0.43, 0.07, 0.58, 0.16), (0.8, 0.9, 0.88, 0.96)]}
WORLD = (0.2, 0.3, 0.8, 0.62)   # the road ahead, with no display over it
BRIGHT = 185


def turned(update_list):
    """Metres to the right of the straight line on which the car was going, in the track data."""
    cars = [update[1] for update in update_list]
    begin, end = cars[field.START + STRAIGHT], cars[field.START + STRAIGHT + TURN]
    length = math.hypot(*begin.velocity)
    forward_x, forward_z = (part / length for part in begin.velocity)
    x, z = end.x - begin.x, end.z - begin.z
    return (z * forward_x - x * forward_z) / 100


def text_kept(normal, mirrored, box):
    """Shares of the bright pixels of one display that the other has, as it is and reversed."""
    from PIL import ImageChops, ImageOps
    size = normal.size
    place = tuple(round(part * size[i % 2]) for i, part in enumerate(box))

    def ink(picture):
        red, green, blue = picture.crop(place).convert("RGB").split()
        return ImageChops.darker(ImageChops.darker(red, green), blue).point(lambda v: 255 if v >= BRIGHT else 0)
    first, second = ink(normal), ink(mirrored)
    count = first.histogram()[255]
    return tuple(ImageChops.multiply(first, other).histogram()[255] / max(count, 1)
                 for other in (second, ImageOps.mirror(second)))


def difference(first, second):
    """Mean difference of two pictures, 0 to 255."""
    from PIL import ImageChops, ImageStat
    return sum(ImageStat.Stat(ImageChops.difference(first, second)).mean) / 3


def pictures(exe, output):
    """One frame on the grid for each display and direction."""
    from PIL import Image
    frames = {}
    for style in STYLES:
        for mode in MODES:
            document = json.loads(SCENARIO.read_text(encoding="utf-8"))
            document["name"] = f"mirrored-race-{style}-{mode}"
            document["graphics"].update(hud_style=style, mirrored=mode)
            document["settings_steps"] = document["settings_steps"][:1]
            document["expect"]["log_contains"] = ["race on circuit-3/mirror" if mode == "On" else "race on circuit-3"]
            document["input"]["replay"] = str((SCENARIO.parent / document["input"]["replay"]).resolve())
            path = output / f"{document['name']}.json"
            path.write_text(json.dumps(document), encoding="utf-8")
            if show_feature.main([str(path), "--renderer", "rt64", "--exe", str(exe), "--output", str(output)]):
                raise SystemExit(f"{document['name']} gave no picture")
            shot = max((output / document["name"]).glob("*/capture/step 1.png"), key=lambda p: p.stat().st_mtime)
            frames[style, mode] = Image.open(shot).convert("RGB")
    return frames


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", help="Path to the built game")
    parser.add_argument("--no-pictures", action="store_true", help="Only compare where the car goes")
    args = parser.parse_args()
    exe = runner.find_executable(args.exe, field.REPO)
    problems = []

    def check(good, text):
        print(("ok   " if good else "FAIL ") + text)
        if not good:
            problems.append(text)

    rows = [(field.START, 0, 0, 0), (STRAIGHT, 1, 0, 0), (TURN, 1, 0, STICK), (30, 1, 0, 0)]
    with ThreadPoolExecutor(2) as pool:
        normal, mirrored = (turned(updates) for updates in pool.map(
            lambda mode: field.drive(exe, f"mirrored-{mode}", 30, rows, False, CIRCUIT, {"mirrored": mode}, folder="mirrored-race"), MODES))
    check(normal > 0.5, f"a right turn goes {normal:.2f} m to the right across the track")
    check(mirrored < -0.5, f"mirrored, the same turn goes {-mirrored:.2f} m to the left across the track")

    if not args.no_pictures:
        from PIL import ImageOps
        output = field.REPO / "artifacts/mirrored-race"
        output.mkdir(parents=True, exist_ok=True)
        frames = pictures(exe, output)
        for style in STYLES:
            first, second = frames[style, "Off"], frames[style, "On"]
            for box in TEXT[style]:
                same, reversed_ = text_kept(first, second, box)
                check(same > 0.9 and same > reversed_ + 0.3, f"{style} display at {box[:2]}: {same:.0%} of the text is the same, {reversed_:.0%} if it were reversed")
            place = tuple(round(part * first.size[i % 2]) for i, part in enumerate(WORLD))
            flipped = difference(first.crop(place), ImageOps.mirror(second).crop(place))
            plain = difference(first.crop(place), second.crop(place))
            check(flipped < plain / 2, f"{style}: the road differs by {flipped:.1f} from the reversed one and by {plain:.1f} from the other")
    return bool(problems)


if __name__ == "__main__":
    raise SystemExit(main())
