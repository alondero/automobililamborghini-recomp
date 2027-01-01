"""Android packaging regression: the APK asset tree the launcher expects."""
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("build_android", ROOT / "scripts/build_android.py")
android = importlib.util.module_from_spec(spec)
spec.loader.exec_module(android)


class AssetLayoutTests(unittest.TestCase):
    """Check the packaged asset layout produced by build_android.py.

    The device assetcheck executes the launcher's Java extraction code against
    the packaged AssetManager, without a ROM or existing app assets.
    """

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="lambo-assets-test-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        native_assets = self.root / "native" / "assets"
        (native_assets / "promptfont").mkdir(parents=True)
        (native_assets / "LatoLatin-Regular.ttf").write_text("font")
        (native_assets / "LatoLatin-Bold.ttf").write_text("bold")
        (native_assets / "LatoLatin-BoldItalic.ttf").write_text("bold italic")
        (native_assets / "NotoEmoji-Regular.ttf").write_text("emoji")
        for name in ("recomp.rcss", "race_hud.rml", "race_hud.rcss", "showroom.rml", "showroom.rcss", "quick_race.rml", "quick_race.rcss",
                     "championship.rml", "championship.rcss", "paint_shop.rml", "paint_shop.rcss",
                     "ghosts.rml", "ghosts.rcss", "replay.rml", "replay.rcss"):
            (native_assets / name).write_text("style")
        (native_assets / "promptfont" / "promptfont.ttf").write_text("font")
        self.root.joinpath("lamborghini.syms.toml").write_text("symbols")
        self.root.joinpath("LICENSE").write_text("license")
        notices = {"SDL.txt": self.root / "SDL-LICENSE.txt"}
        notices["SDL.txt"].write_text("sdl license")
        android.stage_package_assets(
            self.root / "assets", native_assets, self.root, notices
        )
        self.assets = self.root / "assets"

    def test_runtime_files_keep_assetmanager_subdirectory(self):
        for name in android.REQUIRED_RUNTIME_ASSETS:
            self.assertTrue(
                (self.assets / "assets" / name).is_file(), f"missing runtime asset {name}"
            )

    def test_launcher_sidecar_files_present(self):
        self.assertTrue((self.assets / "lamborghini.syms.toml").is_file())
        self.assertTrue((self.assets / "LICENSE").is_file())
        self.assertTrue((self.assets / "licenses" / "SDL.txt").is_file())


class AbiTests(unittest.TestCase):
    def test_only_the_arm64_app_carries_the_driver_loader_hooks(self):
        names = {abi: {path.name for path in android.abi_libraries(Path("native"), abi)}
                 for abi in android.ABI_TRIPLES}
        self.assertEqual(names["arm64-v8a"] - names["x86_64"], {"libmain_hook.so", "libhook_impl.so"})
        self.assertLessEqual(names["x86_64"], names["arm64-v8a"])

    def test_each_abi_builds_in_its_own_directory(self):
        self.assertEqual(android.native_directory("arm64-v8a").name, "native")
        self.assertEqual(android.native_directory("x86_64").name, "native-x86_64")

    def test_a_release_cannot_be_an_emulator_build(self):
        result = subprocess.run(
            [sys.executable, str(ROOT / "scripts/build_android.py"), "--release", "--abi", "x86_64", "--sdk", "unused"],
            capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn("Releases are ARM64 only", result.stderr)


if __name__ == "__main__":
    unittest.main()
