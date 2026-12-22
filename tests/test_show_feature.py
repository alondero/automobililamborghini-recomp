import json
import sys
import tempfile
import unittest
from pathlib import Path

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


if __name__ == "__main__":
    unittest.main()
