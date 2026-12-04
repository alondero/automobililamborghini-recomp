"""Repository-side RecompLauncher integration contract."""
import json
from pathlib import Path
import re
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
        self.assertEqual(data["saves"], ["{data}/lambo_controller_pak.mpk"])
        self.assertEqual(data["folders"]["logs"], [{"path": "{data}/logs"}])
        self.assertEqual(data["mods"], {"loader": "nrm", "data": "LamborghiniRecomp"})
        for setting in data["settings"]:
            self.assertEqual(setting.get("in", "main"), "main")
            self.assertIn("choices", setting)
            self.assertIn("defaults", setting)


class ReleasePackagingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.workflow = (ROOT / ".github/workflows/build-release.yml").read_text(encoding="utf-8")

    def test_release_tags_are_semver_and_drive_versioned_asset_names(self):
        self.assertIn("changelog:", self.workflow)
        self.assertIn('r"v\d+\.\d+\.\d+"', self.workflow)
        version = "lamborghini-recomp-${{ needs.validate-release.outputs.version }}"
        self.assertIn(f"{version}-windows-x64.zip", self.workflow)
        self.assertIn(f"{version}-linux-x64.tar.gz", self.workflow)
        self.assertIn(f"{version}-android-arm64.apk", self.workflow)

    def test_desktop_archives_are_portable_and_include_the_manifest(self):
        linux = self.workflow.split("build-linux:", 1)[1].split("build-windows:", 1)[0]
        windows = self.workflow.split("build-windows:", 1)[1].split("build-android:", 1)[0]
        self.assertIn("runs-on: ubuntu-24.04", linux)
        self.assertIn("cp recomplauncher.json dist/", linux)
        self.assertIn("'recomplauncher.json'", windows)
        self.assertIn("tar", linux)
        self.assertNotIn("lamborghini-recomp-linux-x64.zip", linux)
        self.assertNotIn(".msi", self.workflow.lower())
        self.assertNotIn("graphics.json", linux + windows)
        self.assertNotIn("settings.toml", linux + windows)

    def test_release_notes_cover_platforms_and_required_copy(self):
        release = self.workflow.split("  release:", 1)[1]
        self.assertIn("--notes-file release-notes.md", release)
        for text in ["Supported platforms", "Windows x64", "Linux x64", "Android arm64",
                     "Required game copy", USA_CRC32, USA_SHA256, "RELEASE_CHANGELOG"]:
            self.assertIn(text, release)


class ReadmeLauncherDocumentationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.readme = (ROOT / "README.md").read_text(encoding="utf-8")

    def test_rom_copy_table_is_near_the_top(self):
        before_install = self.readme.split("## Play the release", 1)[0]
        for text in ["Supported game copy", str(USA_SIZE), USA_CRC32, USA_SHA256,
                     ".z64", ".n64", ".v64"]:
            self.assertIn(text, before_install)

    def test_launcher_cli_integration_is_documented(self):
        for text in ["## Launcher and command-line integration", "lamborghini_modern.exe",
                     "./lamborghini_modern", "--game", "--rom", "--data", "--data-dir",
                     "--no-update-check", "RECOMPLAUNCHER_DATA", "portable.txt",
                     "%LOCALAPPDATA%/LamborghiniRecomp", "$XDG_CONFIG_HOME/LamborghiniRecomp"]:
            self.assertIn(text, self.readme)

    def test_feature_and_status_summary_is_explicit(self):
        for text in ["Frame rate:", "Widescreen:", "HD textures:", "Mods:",
                     "Local multiplayer:", "Online play:", "Steam Deck:", "Completeness:",
                     "AI-assisted"]:
            self.assertIn(text, self.readme)


if __name__ == "__main__":
    unittest.main()
