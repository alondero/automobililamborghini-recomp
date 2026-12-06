"""Build scripts reset reconstructible dependency state before pin updates.

The integration fixture uses temporary repositories, so it needs neither the
game ROM nor this checkout's real submodules. The build scripts themselves are
orchestration, so a small source-order check pins their use of the shared
pre-update reset while the temporary repositories exercise the Git behavior.
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

from tools.apply_patches import reset_series_worktrees

ROOT = Path(__file__).resolve().parents[1]


def git_output(repository, *args):
    return subprocess.run(
        ["git", "-C", str(repository), *args],
        capture_output=True,
        text=True,
    )


def git(repository, *args):
    result = git_output(repository, *args)
    if result.returncode:
        raise AssertionError(
            f"git {' '.join(args)} failed in {repository}:\n{result.stdout}{result.stderr}"
        )
    return result.stdout.strip()


class SeriesResetTests(unittest.TestCase):
    def test_uninitialized_series_directories_are_skipped(self):
        temporary = tempfile.TemporaryDirectory(prefix="lambo-submodule-skip-")
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        patches = root / "patches"
        patches.mkdir()
        (patches / "series.txt").write_text("[lib/dep]\n0001.patch\n", encoding="utf-8")
        (patches / "0001.patch").touch()

        self.assertEqual(reset_series_worktrees("windows", root=root), [])


class SubmodulePinUpdateTests(unittest.TestCase):
    """A patched dependency at the old pin blocks checkout of the new pin."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="lambo-submodule-update-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.upstream = self.root / "upstream"
        self.upstream.mkdir()
        git(self.upstream, "init", "-q")
        git(self.upstream, "config", "core.autocrlf", "false")
        source = self.upstream / "source.txt"
        source.write_text("upstream old\n", encoding="utf-8")
        self.commit(self.upstream, "old pin")
        self.old_pin = git(self.upstream, "rev-parse", "HEAD")
        source.write_text("upstream new\n", encoding="utf-8")
        self.commit(self.upstream, "new pin")
        self.new_pin = git(self.upstream, "rev-parse", "HEAD")

        self.checkout = self.root / "checkout"
        self.checkout.mkdir()
        git(self.checkout, "init", "-q")
        patches = self.checkout / "patches"
        patches.mkdir()
        (patches / "series.txt").write_text("[lib/dep]\n0001.patch\n", encoding="utf-8")
        (patches / "0001.patch").touch()
        add = git_output(
            self.checkout,
            "-c", "protocol.file.allow=always",
            "submodule", "add", self.upstream.as_posix(), "lib/dep",
        )
        if add.returncode:
            raise AssertionError(f"submodule fixture setup failed:\n{add.stdout}{add.stderr}")
        self.commit(self.checkout, "record new dependency pin")

        # This is the state left after pulling a pin update while the previous
        # build's patch-applied files still occupy the dependency checkout.
        self.dependency = self.checkout / "lib" / "dep"
        git(self.dependency, "checkout", "-q", self.old_pin)
        (self.dependency / "source.txt").write_text("patched build input\n", encoding="utf-8")
        (self.dependency / "patch-created.txt").write_text("created by a patch\n", encoding="utf-8")

    def commit(self, repository, message):
        git(repository, "add", ".")
        git(
            repository,
            "-c", "user.name=Test",
            "-c", "user.email=test@example.invalid",
            "commit", "-qm", message,
        )

    def update_submodules(self):
        return git_output(self.checkout, "submodule", "update", "--init", "--recursive")

    def test_reset_existing_series_worktrees_allows_pin_update(self):
        blocked = self.update_submodules()
        self.assertNotEqual(blocked.returncode, 0)
        self.assertIn("local changes", blocked.stdout + blocked.stderr)

        self.assertEqual(reset_series_worktrees("windows", root=self.checkout), ["lib/dep"])
        self.assertEqual((self.dependency / "source.txt").read_text(encoding="utf-8"), "upstream old\n")
        self.assertFalse((self.dependency / "patch-created.txt").exists())

        updated = self.update_submodules()
        self.assertEqual(updated.returncode, 0, updated.stdout + updated.stderr)
        self.assertEqual(git(self.dependency, "rev-parse", "HEAD"), self.new_pin)


class BuildScriptWiringTests(unittest.TestCase):
    def test_desktop_scripts_reset_series_worktrees_before_submodule_update(self):
        cases = (
            ("build.ps1", "python tools/apply_patches.py --platform windows --reset-existing"),
            ("build.sh", "python3 tools/apply_patches.py --platform linux --reset-existing"),
        )
        for script, reset_command in cases:
            with self.subTest(script=script):
                text = (ROOT / script).read_text(encoding="utf-8")
                reset = text.index(reset_command)
                update = text.index("git submodule update --init --recursive")
                self.assertLess(reset, update)


if __name__ == "__main__":
    unittest.main()
