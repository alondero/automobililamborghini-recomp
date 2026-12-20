"""Android launcher graphics editor source and compile checks (issue 380)."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

try:  # unittest discovery imports this as tests.test_android_graphics_settings
    from tests.source_text import method_body
except ImportError:  # direct execution from tests/
    from source_text import method_body

ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "android/app/src/main/java/io/github/alondero/lamborghinirecomp"
SETTINGS = JAVA / "GraphicsSettings.java"
FILES = JAVA / "GraphicsFiles.java"
RECOVERY = JAVA / "GraphicsRecovery.java"
LAUNCHER = JAVA / "LauncherActivity.java"
INSTRUMENTATION = ROOT / "android/app/src/androidTest/java/io/github/alondero/lamborghinirecomp/GraphicsRecoveryChecks.java"


class GraphicsSettingsSourceTests(unittest.TestCase):
    def setUp(self):
        self.settings = SETTINGS.read_text(encoding="utf-8")
        self.launcher = LAUNCHER.read_text(encoding="utf-8")
        self.recovery = RECOVERY.read_text(encoding="utf-8")
        self.instrumentation = INSTRUMENTATION.read_text(encoding="utf-8")

    def test_editor_uses_the_shared_runtime_keys_and_schema_choices(self):
        self.assertIn('RESOLUTIONS = {"Auto", "Original2x", "Original"}', self.settings)
        self.assertIn('MSAA = {"None", "MSAA2X", "MSAA4X", "MSAA8X"}', self.settings)
        self.assertIn('REFRESH_RATES = {"Display", "Original", "Manual"}', self.settings)
        save = method_body(self.settings, r"static\s+void\s+save\s*\([^)]*\)\s*throws Exception\s*\{", keep_strings=True)
        for key in ("res_option", "msaa_option", "rr_option", "rr_manual_value"):
            self.assertIn(f'json.put("{key}"', save)
        self.assertIn("MANUAL_MINIMUM = 20", self.settings)
        self.assertIn("MANUAL_MAXIMUM = 240", self.settings)

    def test_editor_and_recovery_share_the_file_and_game_lock(self):
        save = method_body(self.settings, r"static\s+void\s+save\s*\([^)]*\)\s*throws Exception\s*\{", keep_strings=True)
        self.assertIn("new DriverImport.DriverLock(context)", save)
        self.assertIn("GraphicsFiles.configDirectory(context)", save)
        self.assertIn("GraphicsFiles.publish(directory, json)", save)
        self.assertIn("new DriverImport.DriverLock(context)", self.recovery)
        self.assertIn("GraphicsFiles.publish(directory, values, move)", self.recovery)
        files = FILES.read_text(encoding="utf-8")
        self.assertIn('new File(directory, "graphics.json")', files)
        self.assertIn("StandardCopyOption.ATOMIC_MOVE", files)
        self.assertIn("AtomicMoveNotSupportedException", files)

    def test_malformed_json_is_not_silently_replaced(self):
        read_json = method_body(self.settings, r"static\s+JSONObject\s+readJson\s*\([^)]*\)\s*throws Exception\s*\{", keep_strings=True)
        self.assertIn("use low graphics settings first", read_json)
        self.assertIn("catch (JSONException invalid)", read_json)
        self.assertIn("new JSONTokener(text)", read_json)
        self.assertIn("tokener.nextClean() != 0", read_json)

    def test_launcher_shows_refreshes_and_saves_graphics_settings(self):
        build_list = method_body(self.launcher, r"private\s+void\s+buildList\s*\(\s*\)\s*\{", keep_strings=True)
        self.assertIn('ui.row("Graphics settings"', build_list)
        self.assertIn("showGraphicsDialog()", build_list)
        resume = method_body(self.launcher, r"void\s+onResume\s*\(\s*\)\s*\{")
        self.assertIn("showGraphicsSettings();", resume)
        dialog = method_body(self.launcher, r"private\s+void\s+showGraphicsDialog\s*\(\s*\)\s*\{")
        self.assertNotIn('if ("Manual".equals(refresh))', dialog)
        self.assertIn("manual = Integer.parseInt", dialog)
        save = method_body(self.launcher, r"private\s+void\s+saveGraphicsSettings\s*\([^)]*\)\s*\{")
        self.assertIn("GraphicsSettings.save(this, values)", save)
        self.assertIn("showGraphicsSettings();", save)

    def test_instrumentation_covers_editor_file_behavior(self):
        for expected in (
            "launcher resolution write",
            "launcher anti-aliasing write",
            "launcher frame-rate write",
            "launcher edit keeps unknown settings",
            "out-of-range manual rate leaves config unchanged",
            "launcher edit preserves malformed settings for recovery",
            "launcher rejects trailing graphics JSON without discarding it",
            "running game blocks launcher graphics edit",
        ):
            self.assertIn(expected, self.instrumentation)


@unittest.skipUnless(shutil.which("javac"), "JDK not installed")
class GraphicsSettingsCompileTests(unittest.TestCase):
    def test_graphics_file_owner_compiles_with_the_android_boundary(self):
        stubs = {
            "android/content/Context.java": "package android.content; public class Context { public java.io.File getFilesDir() { return new java.io.File(\"files\"); } }",
            "android/content/ContextWrapper.java": "package android.content; public class ContextWrapper extends Context { private final Context base; public ContextWrapper(Context base) { this.base = base; } public java.io.File getFilesDir() { return base == null ? super.getFilesDir() : base.getFilesDir(); } }",
            "android/util/Log.java": "package android.util; public class Log { public static int w(String tag,String msg,Throwable t) { return 0; } }",
            "org/json/JSONException.java": "package org.json; public class JSONException extends Exception { public JSONException(String message) { super(message); } }",
            "org/json/JSONTokener.java": "package org.json; public class JSONTokener { public JSONTokener(String source) {} public char nextClean() throws JSONException { return 0; } }",
            "org/json/JSONObject.java": """package org.json;
public class JSONObject {
 public JSONObject() {}
 public JSONObject(String source) throws JSONException {}
 public JSONObject(JSONTokener tokener) throws JSONException {}
 public Object opt(String key) { return null; }
 public JSONObject put(String key, Object value) throws JSONException { return this; }
 public JSONObject put(String key, int value) throws JSONException { return this; }
 public JSONObject put(String key, boolean value) throws JSONException { return this; }
 public String toString(int indent) throws JSONException { return "{}"; }
 public String getString(String key) throws JSONException { return ""; }
 public int getInt(String key) throws JSONException { return 0; }
 public double getDouble(String key) throws JSONException { return 0; }
 public boolean getBoolean(String key) throws JSONException { return false; }
 public JSONObject getJSONObject(String key) throws JSONException { return new JSONObject(); }
}""",
            "io/github/alondero/lamborghinirecomp/DriverImport.java": """package io.github.alondero.lamborghinirecomp;
final class DriverImport {
 static final class DriverLock implements AutoCloseable {
  DriverLock(android.content.Context context) throws Exception {}
  public void close() throws Exception {}
 }
}""",
        }
        with tempfile.TemporaryDirectory(prefix="lambo-android-graphics-") as temporary:
            tree = Path(temporary)
            files = []
            for name, source in stubs.items():
                path = tree / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(source, encoding="utf-8")
                files.append(str(path))
            files.extend(str(path) for path in (FILES, SETTINGS, RECOVERY, INSTRUMENTATION))
            result = subprocess.run(["javac", "-d", str(tree / "out"), *files], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
