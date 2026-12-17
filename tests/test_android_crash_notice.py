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

try:  # unittest discovery imports this as tests.test_android_crash_notice
    from tests.source_text import method_body
except ImportError:  # direct execution from tests/
    from source_text import method_body

ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "android/app/src/main/java/io/github/alondero/lamborghinirecomp"
NOTICE = JAVA / "CrashNotice.java"
TEST = ROOT / "tests/android/CrashNoticeTest.java"


class LauncherSourceTests(unittest.TestCase):
    def setUp(self):
        self.launcher = (JAVA / "LauncherActivity.java").read_text(encoding="utf-8")

    def test_play_records_the_launch_before_starting_the_game(self):
        prepare = method_body(
            self.launcher,
            r"private\s+void\s+prepare\s*\(\s*Uri\s+\w+\s*\)\s*\{")
        self.assertRegex(prepare, r"recordLaunch\(\);\s*startActivity\(new Intent\(this, GameActivity\.class\)\)")

    def test_resume_checks_the_last_launch(self):
        resume = method_body(self.launcher, r"void\s+onResume\s*\(\s*\)\s*\{")
        self.assertIn("checkLastLaunch();", resume)

    def test_driver_changes_forget_the_launch(self):
        import_driver = method_body(
            self.launcher,
            r"private\s+void\s+importDriver\s*\(\s*Uri\s+\w+\s*\)\s*\{")
        self.assertRegex(import_driver, r"if\s*\(\s*changed\s*\)\s*forgetLaunch\(\);")
        build_list = method_body(
            self.launcher, r"private\s+void\s+buildList\s*\(\s*\)\s*\{")
        self.assertRegex(
            build_list,
            r"DriverImport\.useSystem\(this\);\s*forgetLaunch\(\);")

    def test_driver_row_names_the_adreno_7xx_requirement(self):
        show_driver = method_body(
            self.launcher,
            r"private\s+void\s+showDriver\s*\(\s*\)\s*\{", keep_strings=True)
        self.assertIn("Adreno 7xx needs a recent Turnip build", show_driver)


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
