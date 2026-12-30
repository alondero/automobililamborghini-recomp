"""The PS5 package: the bundled HD pack, the version and the release job."""
import json
from pathlib import Path
import re
import tempfile
import unittest
from unittest import mock
import zipfile

from scripts import build_ps5

ROOT = Path(__file__).resolve().parents[1]
UNKNOWN_COMPRESSION = 93  # zstd, which the real pack uses and Python cannot unpack


class HdTexturesTests(unittest.TestCase):
    def test_pack_starts_off_and_keeps_its_textures(self):
        with tempfile.TemporaryDirectory() as folder:
            release, title = Path(folder, "release"), Path(folder, "title")
            release.mkdir()
            (title / "licenses").mkdir(parents=True)
            manifest = {"id": "automobili-lamborghini-rt64-hd", "version": "0.3.0", "enabled_by_default": True}
            source = release / build_ps5.HD_PACK
            with zipfile.ZipFile(source, "w") as pack:
                pack.writestr("mod.json", json.dumps(manifest))
                pack.writestr("a.dds", b"texture bytes")
                pack.getinfo("a.dds").compress_type = UNKNOWN_COMPRESSION
            with zipfile.ZipFile(release / build_ps5.HD_METADATA, "w") as metadata:
                for name in build_ps5.HD_NOTICES:
                    metadata.writestr(name, name)
            before = source.read_bytes()

            build_ps5.add_hd_textures(title, release)

            self.assertEqual(source.read_bytes(), before, "the downloaded pack must not change")
            with zipfile.ZipFile(title / "data/mods" / build_ps5.HD_PACK) as pack:
                self.assertEqual(sorted(pack.namelist()), ["a.dds", "mod.json"])
                self.assertEqual(json.loads(pack.read("mod.json")), manifest | {"enabled_by_default": False})
                texture = pack.getinfo("a.dds")
                self.assertEqual(texture.compress_type, UNKNOWN_COMPRESSION)
                with zipfile.ZipFile(source) as original:
                    self.assertEqual(texture.header_offset, original.getinfo("a.dds").header_offset)
            self.assertEqual([file.name for file in (title / "data").iterdir()], ["mods"],
                             "a settings file here would replace the player's on every update")
            self.assertEqual({file.name for file in (title / "licenses/hd-textures").iterdir()},
                             set(build_ps5.HD_NOTICES))


class ToolchainTests(unittest.TestCase):
    def test_finds_versioned_lld_installed_by_lld_18(self):
        with mock.patch.object(build_ps5.shutil, "which",
                               side_effect=lambda name: "/usr/bin/ld.lld-18" if name == "ld.lld-18" else None):
            self.assertEqual(build_ps5.find_linker(), "/usr/bin/ld.lld-18")

    def test_finds_plain_lld_when_no_versioned_name_exists(self):
        with mock.patch.object(build_ps5.shutil, "which",
                               side_effect=lambda name: "/usr/bin/ld.lld" if name == "ld.lld" else None):
            self.assertEqual(build_ps5.find_linker(), "/usr/bin/ld.lld")

    def test_missing_lld_names_the_package(self):
        with mock.patch.object(build_ps5.shutil, "which", return_value=None):
            with self.assertRaisesRegex(RuntimeError, "lld-18"):
                build_ps5.find_linker()

    def test_game_build_passes_its_guest_tools_to_cmake(self):
        # build_game deletes the generated sources under ROOT, so keep it out of the real checkout.
        with tempfile.TemporaryDirectory() as folder, \
                mock.patch.object(build_ps5, "ROOT", Path(folder)), \
                mock.patch.object(build_ps5, "WORK", Path(folder, "build-ps5")), \
                mock.patch.object(build_ps5, "run") as run:
            build_ps5.build_game({}, 2, "/usr/bin/clang-18", "/usr/bin/ld.lld-18")
        configure = next(call for call in run.call_args_list
                         if call.args[:2] == ("cmake", "-S") and call.args[2] == Path(folder))
        self.assertIn("-DLAMBO_GUEST_CLANG=/usr/bin/clang-18", configure.args)
        self.assertIn("-DLAMBO_GUEST_LINKER=/usr/bin/ld.lld-18", configure.args)


class ReleaseTests(unittest.TestCase):
    def test_version_follows_the_project(self):
        self.assertRegex(build_ps5.content_version(), r"^\d{2}\.\d{3}\.\d{3}$")
        project = re.search(r"VERSION (\d+\.\d+\.\d+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
                            .split("project(lamborghini_modern", 1)[1]).group(1)
        self.assertEqual([int(part) for part in build_ps5.content_version().split(".")],
                         [int(part) for part in project.split(".")])

    def test_the_release_publishes_the_package(self):
        workflow = (ROOT / ".github/workflows/build-release.yml").read_text(encoding="utf-8")
        release = workflow[workflow.index("\n  release:\n"):]
        self.assertIn("build-ps5", release.split("runs-on", 1)[0])
        self.assertIn("-ps5.zip", release)
        title = json.loads((ROOT / "ps5/sce_sys/game.json").read_text(encoding="utf-8"))["titleId"]
        self.assertIn(f"-ps5.zip\" {title}", workflow)
        verifier = (ROOT / ".claude/skills/release/scripts/verify-release.sh").read_text(encoding="utf-8")
        self.assertIn("-ps5.zip", verifier)


if __name__ == "__main__":
    unittest.main()
