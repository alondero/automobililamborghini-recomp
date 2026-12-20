"""Repository-side RecompLauncher integration contract."""
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
USA_SIZE = 4_194_304
USA_CRC32 = "a4374eac"
USA_SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c"


def manifest():
    return json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))


class LauncherManifestTests(unittest.TestCase):
    def test_game_input_identifies_the_supported_usa_copy(self):
        data = manifest()
        self.assertEqual(data["format"], 1)
        self.assertNotIn("game", data)
        inputs = [entry for entry in data["inputs"] if entry.get("role") == "game"]
        self.assertEqual(len(inputs), 1)
        game = inputs[0]
        self.assertEqual(game["id"], "game")
        self.assertEqual({extension for fmt in game["formats"] for extension in fmt["extensions"]},
                         {"z64", "n64", "v64"})
        self.assertEqual(game["check"]["ids"], ["NLCE"])
        self.assertEqual(game["dumps"], [{
            "name": "Automobili Lamborghini (USA)",
            "size": USA_SIZE,
            "crc32": USA_CRC32,
        }])

    def test_start_uses_launcher_flags_and_one_data_root(self):
        args = manifest()["start"]["args"]
        self.assertEqual(args[:4], ["--game", "{input:game}", "--data", "{data}"])
        self.assertIn("--play", args)
        self.assertIn("--no-update-check", args)
        self.assertNotIn("--rom", args)
        self.assertNotIn("--data-dir", args)

    def test_system_config_and_save_contract_is_present(self):
        data = manifest()
        self.assertEqual(data["system"]["windows"]["version"], "10")
        self.assertEqual(data["system"]["windows"]["graphics"], {"d3d12": "12.0"})
        self.assertEqual(data["system"]["linux"]["glibc"], "2.39")
        self.assertEqual(data["system"]["linux"]["graphics"], {"vulkan": "1.2"})
        self.assertEqual(data["config"][0]["format"], "json")
        self.assertEqual(data["config"][0]["file"], [{"path": "{data}/graphics.json"}])
        self.assertEqual(data["saves"], [
            "{data}/lambo_controller_pak.p1.mpk",
            "{data}/lambo_controller_pak.p2.mpk",
            "{data}/lambo_controller_pak.p3.mpk",
            "{data}/lambo_controller_pak.p4.mpk",
            "{data}/lambo_controller_pak.mpk",
        ])
        self.assertEqual(data["folders"]["logs"], [{"path": "{data}/logs"}])
        self.assertEqual(data["mods"], {"loader": "nrm", "data": "LamborghiniRecomp"})
        for setting in data["settings"]:
            self.assertEqual(setting.get("in", "main"), "main")
            self.assertIn("choices", setting)
            self.assertIn("defaults", setting)


if __name__ == "__main__":
    unittest.main()
