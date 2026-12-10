"""After a game crash, the Android launcher must say so instead of returning silently (issue 479).

The decision (CrashNotice.java, no Android dependency) is compiled with the host
javac and run by tests/android/CrashNoticeTest.java; that part is skipped
without a JDK. The source checks below need no JDK.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "android/app/src/main/java/io/github/alondero/lamborghinirecomp"
NOTICE = JAVA / "CrashNotice.java"
TEST = ROOT / "tests/android/CrashNoticeTest.java"


def method(source, signature):
    match = re.search(re.escape(signature) + r".*?\n    \}", source, re.S)
    if match is None:
        raise AssertionError(f"missing {signature}")
    return match.group(0)


class LauncherSourceTests(unittest.TestCase):
    def setUp(self):
        self.launcher = (JAVA / "LauncherActivity.java").read_text(encoding="utf-8")

    def test_play_records_the_launch_before_starting_the_game(self):
        prepare = method(self.launcher, "private void prepare(Uri uri)")
        self.assertRegex(prepare, r"recordLaunch\(\);\s*startActivity\(new Intent\(this, GameActivity\.class\)\)")

    def test_resume_checks_the_last_launch(self):
        self.assertRegex(self.launcher, r"void onResume\(\) \{[^}]*checkLastLaunch\(\);")

    def test_driver_changes_forget_the_launch(self):
        self.assertIn("forgetLaunch();", method(self.launcher, "private void importDriver(Uri uri)"))
        self.assertRegex(self.launcher, r"DriverImport\.useSystem\(this\);\s*forgetLaunch\(\);")

    def test_driver_row_names_the_adreno_7xx_requirement(self):
        self.assertIn("Adreno 7xx needs a recent Turnip build", method(self.launcher, "private void showDriver()"))


@unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK not installed")
class CrashNoticeTests(unittest.TestCase):
    def test_crash_decision_and_hints(self):
        with tempfile.TemporaryDirectory() as out:
            subprocess.run(["javac", "-d", out, str(NOTICE), str(TEST)], check=True)
            result = subprocess.run(
                ["java", "-cp", out, "io.github.alondero.lamborghinirecomp.CrashNoticeTest"],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("OK", result.stdout)


if __name__ == "__main__":
    unittest.main()
