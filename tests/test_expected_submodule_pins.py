"""Expected dependency pins must independently match recorded gitlinks."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from tools.check_expected_submodule_pins import ROOT, verify_expected_pins


class ExpectedSubmodulePinTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="lambo-pin-expectation-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        subprocess.check_call(["git", "init", "-q"], cwd=self.root)
        subprocess.check_call(["git", "config", "user.name", "Fixture"], cwd=self.root)
        subprocess.check_call(["git", "config", "user.email", "fixture@example.invalid"], cwd=self.root)

    def commit_gitlink(self, relative, sha):
        subprocess.check_call(["git", "update-index", "--add", "--cacheinfo", f"160000,{sha},{relative}"],
                              cwd=self.root)
        subprocess.check_call(["git", "-c", "commit.gpgsign=false", "commit", "--allow-empty", "-qm", "pin"],
                              cwd=self.root)

    def expectations(self, sha):
        path = self.root / "expected.json"
        path.write_text(json.dumps({"submodules": {"lib/dep": {"sha": sha}}}), encoding="utf-8")
        return path

    def test_matching_gitlink_passes(self):
        sha = "1" * 40
        self.commit_gitlink("lib/dep", sha)
        self.assertEqual(verify_expected_pins(self.root, self.expectations(sha)), [])

    def test_mismatch_reports_actual_expected_and_path(self):
        self.commit_gitlink("lib/dep", "1" * 40)
        mismatch = verify_expected_pins(self.root, self.expectations("2" * 40))
        self.assertEqual(mismatch, [("lib/dep", "1" * 40, "2" * 40, "unknown upstream")])

    def test_plain_directory_is_rejected(self):
        (self.root / "lib").mkdir()
        (self.root / "lib/dep").mkdir()
        (self.root / "lib/dep/file.txt").write_text("not a submodule\n", encoding="utf-8")
        subprocess.check_call(["git", "add", "."], cwd=self.root)
        subprocess.check_call(["git", "-c", "commit.gpgsign=false", "commit", "-qm", "plain"], cwd=self.root)
        with self.assertRaisesRegex(ValueError, "not a submodule gitlink"):
            verify_expected_pins(self.root, self.expectations("1" * 40))

    @unittest.skipUnless((ROOT / ".git").exists(), "git checkout required")
    def test_checked_in_expectations_match_this_checkout(self):
        self.assertEqual(verify_expected_pins(), [])


if __name__ == "__main__":
    unittest.main()
