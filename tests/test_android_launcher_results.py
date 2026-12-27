"""The Android launcher must route every file-picker result to the action that asked for it.

A picker result that is not handled is dropped without an error, which leaves
ROM import, driver import, diagnostics export and track setup doing nothing.
The source checks need no JDK. The routing itself (PickerResults.java, no
Android dependency) is compiled with the host javac and run by
tests/android/PickerResultsTest.java; that part is skipped without a JDK.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

try:  # unittest discovery imports this as tests.test_android_launcher_results
    from tests.source_text import method_body, strip_non_code
except ImportError:  # direct execution from tests/
    from source_text import method_body, strip_non_code

ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "android/app/src/main/java/io/github/alondero/lamborghinirecomp"
ROUTER = JAVA / "PickerResults.java"
TEST = ROOT / "tests/android/PickerResultsTest.java"
CODES = {"IMPORT_ROM", "IMPORT_DRIVER", "EXPORT_DIAGNOSTICS", "WDC_ROM"}


def picker_requests(call=r"(?:openFile|startPicker)"):
    """Request-code argument of every picker the app's own sources open."""
    found = []
    for path in sorted(JAVA.glob("*.java")):
        source = strip_non_code(path.read_text(encoding="utf-8"))
        for match in re.finditer(rf"(?<!void )(?<!boolean ){call}\(", source):
            depth, end = 1, match.end()
            while depth:
                depth += {"(": 1, ")": -1}.get(source[end], 0)
                end += 1
            found.append((path.name, source[match.end():end - 1].rsplit(",", 1)[-1].strip()))
    return found


class LauncherResultSourceTests(unittest.TestCase):
    def test_every_picker_uses_a_routed_request_code(self):
        # openFile passes its own argument on to startPicker.
        requests = [item for item in picker_requests() if item != ("LauncherActivity.java", "request")]
        for name, code in requests:
            self.assertRegex(code, r"^PickerResults\.[A-Z_]+$", f"{name} starts a picker with {code}")
        self.assertEqual({code.split(".")[1] for _, code in requests}, CODES)

    def test_a_device_without_a_picker_does_not_close_the_app(self):
        self.assertEqual(picker_requests("startActivityForResult"), [("LauncherActivity.java", "request")],
                         "every picker must go through startPicker")
        source = (JAVA / "LauncherActivity.java").read_text(encoding="utf-8")
        body = method_body(source, r"boolean\s+startPicker\s*\([^)]*\)\s*\{")
        self.assertIn("catch (ActivityNotFoundException", body)
        # The photo picker answers this one and restarts itself forever without the document picker.
        for path in JAVA.glob("*.java"):
            self.assertNotIn("ACTION_GET_CONTENT", strip_non_code(path.read_text(encoding="utf-8")), path.name)

    def test_launcher_delivers_results_to_the_router(self):
        source = (JAVA / "LauncherActivity.java").read_text(encoding="utf-8")
        handler = method_body(source, r"void\s+onActivityResult\s*\([^)]*\)\s*\{")
        self.assertIn("PickerResults.deliver(request, result == RESULT_OK", handler)
        for action in ("importRom", "importDriver", "exportDiagnostics", "prepareTracks"):
            body = method_body(
                handler,
                rf"public\s+void\s+{action}\s*\(\s*Uri\s+\w+\s*\)\s*\{{")
            self.assertTrue(body.strip(),
                            f"{action} must do something with the picked document")


@unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK not installed")
class PickerResultsTests(unittest.TestCase):
    def test_each_request_reaches_its_action(self):
        with tempfile.TemporaryDirectory() as out:
            subprocess.run(["javac", "-d", out, str(ROUTER), str(TEST)], check=True)
            result = subprocess.run(
                ["java", "-cp", out, "io.github.alondero.lamborghinirecomp.PickerResultsTest"],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("OK", result.stdout)


if __name__ == "__main__":
    unittest.main()
