import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import show_feature  # noqa: E402

try:
    from PIL import Image
except ImportError:
    Image = None


class ShowFeatureTests(unittest.TestCase):
    def test_every_entry_points_at_real_files_and_runs_without_a_window(self):
        for name, (_, scenario, sources, page) in show_feature.FEATURES.items():
            with self.subTest(feature=name):
                document = json.loads((ROOT / f"scenarios/{scenario}.json").read_text(encoding="utf-8"))
                self.assertTrue(document["headless"])
                for path in (*sources, page):
                    self.assertTrue((ROOT / path).is_file(), path)

    def test_rt64_run_is_the_same_scenario_in_a_window(self):
        with tempfile.TemporaryDirectory() as temp:
            path, screens = show_feature.rt64_scenario(ROOT / "scenarios/native-options-walk.json", temp)
            document = json.loads(path.read_text(encoding="utf-8"))
            self.assertEqual(screens, [32, 33, 34, 35, 36])
            self.assertFalse(document["headless"])
            self.assertNotIn("capture", document)
            self.assertIn("option 2 = 1", document["expect"]["log_contains"])
            self.assertTrue(Path(document["input"]["replay"]).is_file())
            show_feature.run_game_scenario.load_scenario(path)

    def test_rt64_run_finds_the_ghosts_of_the_scenario(self):
        with tempfile.TemporaryDirectory() as temp:
            path, _ = show_feature.rt64_scenario(ROOT / "scenarios/frontend-pages.json", temp)
            for ghost in json.loads(path.read_text(encoding="utf-8"))["ghosts"]:
                self.assertTrue(Path(ghost).is_file(), ghost)

    def test_each_settings_step_has_its_own_time(self):
        log = "\n".join(f"[2026-12-25 12:00:{second}] [info] [steps] step={step} frame=1 set={{}}"
                        for second, step in ((10, 1), (14, 2)))
        spans = show_feature.step_intervals(log)
        self.assertEqual(list(spans), ["step 1", "step 2"])
        self.assertEqual(spans["step 1"][1] + 1, spans["step 2"][0])

    @unittest.skipUnless(Image, "Pillow is not installed")
    def test_frame_comparisons_see_what_changed_and_where(self):
        with tempfile.TemporaryDirectory() as temp:
            frames = {}
            for step, light in ((1, 0), (2, 0), (3, 90)):
                picture = Image.new("RGB", (40, 20), (20, 20, 20))
                picture.paste((20 + light,) * 3, (0, 0, 20, 20))
                frames[f"step {step}"] = Path(temp) / f"{step}.png"
                picture.save(frames[f"step {step}"])
            frames["step 5"] = Path(temp) / "5.png"
            Image.new("RGB", (40, 20), (120, 80, 60)).save(frames["step 5"])
            good = [{"steps": [1, 2], "identical": True},
                    {"steps": [1, 3], "box": [0, 0, 0.5, 1], "changed_at_least": 1, "brighter_at_least": 89},
                    {"steps": [1, 3], "box": [0.5, 0, 1, 1], "identical": True, "changed_at_most": 0},
                    {"steps": [3, 3], "box": [0.5, 0, 0.9, 1], "second_box": [0, 0, 0.5, 1], "brighter_at_least": 89},
                    {"steps": [1, 5], "redder_at_least": 1.9}]
            self.assertEqual(show_feature.failed_comparisons(good, frames), [])
            bad = [{"steps": [1, 3], "identical": True}, {"steps": [1, 2], "changed_at_least": 0.1},
                   {"steps": [1, 3], "detail_at_most": 1}, {"steps": [1, 4], "identical": True},
                   {"steps": [3, 3], "box": [0, 0, 0.5, 1], "second_box": [0.5, 0, 1, 1], "brighter_at_least": 1},
                   {"steps": [1, 3], "redder_at_least": 1.1}]
            self.assertEqual(len(show_feature.failed_comparisons(bad, frames)), len(bad))

    def test_frames_come_from_the_settled_part_of_each_screen(self):
        log = "\n".join((
            "[2026-12-25 12:00:10] [debug] [menu] vi=1  screen=32 sub=4 (was 4/4)",
            "[2026-12-25 12:00:11] [debug] [menu] vi=2  screen=32 sub=32 (was 32/4)",
            "unrelated line",
            "[2026-12-25 12:00:20] [debug] [menu] vi=3  screen=4 sub=32 (was 32/32)",
        ))
        spans = show_feature.intervals(log, [32, 33])
        self.assertEqual(list(spans), ["screen 32"])
        start, end = spans["screen 32"]
        self.assertEqual(end - start, 8)
        shots = [Path(f"{start + offset:.3f}.png") for offset in (-1, 2, 6.5, 7.5, 9)]
        self.assertEqual(show_feature.choose(shots, spans), [("screen 32", shots[2])])

    def test_race_frames_are_spread_over_the_race(self):
        spans = show_feature.intervals("[2026-12-25 12:00:10] [debug] [state] vi=5  state=8 (was 7)", [])
        start = spans["race"][0]
        shots = [Path(f"{start + index}.png") for index in range(-3, 12)]
        self.assertEqual([shot for _, shot in show_feature.choose(shots, spans)],
                         [shots[index] for index in (4, 6, 8, 10, 12, 14)])
        self.assertEqual(show_feature.intervals("", []), {})

    @unittest.skipUnless(Image, "Pillow needed; run: python -m pip install -r tools/requirements.txt")
    def test_reads_the_virtual_display_and_notices_a_blank_frame(self):
        header = [0] * 25
        header[0], header[1], header[4], header[5] = 104, 7, 2, 2
        header[11], header[12], header[19] = 32, 8, 1
        pixels = bytes((1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0, 250, 251, 252, 0))
        data = struct.pack(">25I", *header) + bytes(4 + 12) + pixels
        frame = show_feature.read_xwd(data)
        self.assertEqual([frame.getpixel(at) for at in ((0, 0), (1, 0), (1, 1))],
                         [(3, 2, 1), (6, 5, 4), (252, 251, 250)])
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "frame.png"
            frame.save(path)
            self.assertFalse(show_feature.is_blank(path))
            Image.new("RGB", (8, 8)).save(path)
            self.assertTrue(show_feature.is_blank(path))

    @unittest.skipUnless(Image, "Pillow needed; run: python -m pip install -r tools/requirements.txt")
    def test_contact_sheet_holds_every_frame(self):
        with tempfile.TemporaryDirectory() as temp:
            colors = [(200, 0, 0), (0, 200, 0), (0, 0, 200), (200, 200, 0)]
            frames = []
            for index, color in enumerate(colors):
                frames.append(Path(temp) / f"{index}.bmp")
                Image.new("RGB", (32, 24), color).save(frames[-1])
            output = Path(temp) / "evidence.png"
            show_feature.contact_sheet(frames, output)
            with Image.open(output) as sheet:
                self.assertEqual(sheet.size, (96, 76))
                self.assertLessEqual(set(colors), {color for _, color in sheet.getcolors(9999)})

    def test_a_picture_is_only_taken_of_the_game_that_this_run_started(self):
        windows = {71: "another game", 72: "this game"}
        with mock.patch.object(show_feature.drive_input, "initialize_windows"), \
                mock.patch.object(show_feature.drive_input, "find_window",
                                  side_effect=lambda process: (process if process in windows else None, "")), \
                mock.patch.object(show_feature.drive_input, "grab", side_effect=windows.get), \
                show_feature.desktop_window(None) as picture:
            with mock.patch.object(show_feature.run_game_scenario, "game_process", None):
                self.assertIsNone(picture())
            with mock.patch.object(show_feature.run_game_scenario, "game_process", 72):
                self.assertEqual(picture(), "this game")


if __name__ == "__main__":
    unittest.main()
