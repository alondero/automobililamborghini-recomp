"""Run GameActivity's touch-release and touch-visibility callbacks against a minimal Android boundary."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.patched_source import ROOT
try:  # unittest discovery imports this as tests.test_android_activity_lifecycle
    from tests.test_android_touch_overlay import STUBS as TOUCH_STUBS
except ImportError:  # direct execution from tests/
    from test_android_touch_overlay import STUBS as TOUCH_STUBS

JAVA = ROOT / "android/app/src/main/java/io/github/alondero/lamborghinirecomp"


@unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK not installed")
class ActivityLifecycleTests(unittest.TestCase):
    def test_surface_loss_releases_controls_without_activity_pause(self):
        stubs = dict(TOUCH_STUBS)
        stubs.update({
            "android/os/Bundle.java": "package android.os; public class Bundle {}",
            "android/os/Looper.java": "package android.os; public class Looper { public static Looper getMainLooper() { return null; } }",
            "android/os/Handler.java": """package android.os;
public class Handler {
 public static Runnable pending;
 public Handler(Looper l) {}
 public boolean post(Runnable r) { pending = r; return true; }
 public boolean postDelayed(Runnable r, long ms) { pending = r; return true; }
 public void removeCallbacks(Runnable r) { if (pending == r) pending = null; }
 public static void runPending() { Runnable r = pending; pending = null; if (r != null) r.run(); }
}""",
            "android/system/Os.java": "package android.system; public class Os { public static void setenv(String a,String b,boolean c) {} }",
            "android/content/SharedPreferences.java": """package android.content;
public interface SharedPreferences {
 String getString(String key, String fallback);
 Editor edit();
 interface Editor { Editor putString(String key, String value); void apply(); }
}""",
            "android/hardware/input/InputManager.java": """package android.hardware.input;
import android.os.Handler;
public class InputManager {
 public static InputManager instance = new InputManager();
 public static InputDeviceListener listener;
 public interface InputDeviceListener {
  void onInputDeviceAdded(int deviceId);
  void onInputDeviceRemoved(int deviceId);
  void onInputDeviceChanged(int deviceId);
 }
 public void registerInputDeviceListener(InputDeviceListener l, Handler h) { listener = l; }
 public void unregisterInputDeviceListener(InputDeviceListener l) { if (listener == l) listener = null; }
}""",
            "android/view/InputDevice.java": """package android.view;
public class InputDevice {
 public static int[] ids = new int[0];
 public static int[] getDeviceIds() { return ids; }
}""",
            "android/view/SurfaceHolder.java": """package android.view;
public interface SurfaceHolder {
 interface Callback { void surfaceCreated(SurfaceHolder h); void surfaceChanged(SurfaceHolder h,int f,int w,int t); void surfaceDestroyed(SurfaceHolder h); }
 void addCallback(Callback c);
}""",
            "android/widget/RelativeLayout.java": """package android.widget;
public class RelativeLayout {
 public static Object addedView;
 public void addView(Object o, LayoutParams p) { addedView = o; }
 public static class LayoutParams { public static int MATCH_PARENT=-1; public LayoutParams(int a,int b) {} }
}""",
            "org/libsdl/app/SDLControllerManager.java": """package org.libsdl.app;
public class SDLControllerManager { public static boolean isDeviceSDLJoystick(int deviceId) { return deviceId >= 0; } }""",
            "org/libsdl/app/SDLActivity.java": """package org.libsdl.app;
import android.view.SurfaceHolder;
public class SDLActivity extends android.content.Context {
 protected android.widget.RelativeLayout mLayout = new android.widget.RelativeLayout();
 protected Surface mSurface = new Surface();
 public static int down,up,pauses;
 public static final int MODE_PRIVATE = 0;
 public static final String INPUT_SERVICE = "input";
 public static android.content.SharedPreferences prefs;
 public static class Surface { public SurfaceHolder getHolder() { return c -> {}; } }
 public static class Info { public String nativeLibraryDir="native"; }
 public Info getApplicationInfo() { return new Info(); }
 public java.io.File getCacheDir() { return new java.io.File("cache"); }
 public android.content.SharedPreferences getSharedPreferences(String name, int mode) { return prefs; }
 public Object getSystemService(String name) { return android.hardware.input.InputManager.instance; }
 protected String[] getLibraries() { return null; }
 public void loadLibraries() {}
 protected void onCreate(android.os.Bundle state) {}
 protected void onResume() {}
 protected void onPause() { ++pauses; }
 protected void onDestroy() {}
 public static void onNativeKeyDown(int key) { ++down; }
 public static void onNativeKeyUp(int key) { ++up; }
}""",
            "io/github/alondero/lamborghinirecomp/NativeMenu.java": """package io.github.alondero.lamborghinirecomp;
final class NativeMenu { static boolean open; static boolean isOpen() { return open; } }""",
            "io/github/alondero/lamborghinirecomp/DriverImport.java": "package io.github.alondero.lamborghinirecomp; class DriverImport { static void configure(Object o) {} static void releaseGameLock() {} }",
            "io/github/alondero/lamborghinirecomp/ActivityTest.java": """package io.github.alondero.lamborghinirecomp;
import android.hardware.input.InputManager;
import android.view.InputDevice;
import android.view.MotionEvent;
import org.libsdl.app.SDLActivity;
public class ActivityTest {
 // Density is 1 in the Android stubs, so these are the same 1280x720 geometry
 // points as tests/android/TouchOverlayTest.java.
 static final float A_X = 1206, A_Y = 608, B_X = 1114, B_Y = 650;
 static final float MENU_X = 1230, MENU_Y = 27;

 static class Prefs implements android.content.SharedPreferences {
  final java.util.HashMap<String,String> values = new java.util.HashMap<>();
  public String getString(String key,String fallback) { return values.containsKey(key) ? values.get(key) : fallback; }
  public Editor edit() { return new Editor() {
   public Editor putString(String key,String value) { values.put(key,value); return this; }
   public void apply() {}
  }; }
 }
 static void check(boolean value, String what) { if (!value) throw new AssertionError(what); }
 static void noController() { InputDevice.ids = new int[] {-1}; }
 static void controller() { InputDevice.ids = new int[] {3}; }
 static void resetCounts() { SDLActivity.down = SDLActivity.up = 0; }
 static TouchOverlay overlay() { return (TouchOverlay) android.widget.RelativeLayout.addedView; }
 static MotionEvent event(int action, int index, int[] ids, float[] xs, float[] ys) {
  return new MotionEvent(action, index, ids, xs, ys);
 }
 static boolean single(TouchOverlay overlay, int action, float x, float y) {
  return overlay.onTouchEvent(event(action, 0, new int[] {0}, new float[] {x}, new float[] {y}));
 }
 static boolean claims(TouchOverlay overlay, float x, float y) {
  boolean claimed = single(overlay, MotionEvent.ACTION_DOWN, x, y);
  if (claimed) single(overlay, MotionEvent.ACTION_UP, x, y);
  return claimed;
 }
 static TouchOverlay create(GameActivity activity) {
  activity.onCreate(null);
  TouchOverlay overlay = overlay();
  overlay.onSizeChanged(1280, 720, 0, 0);
  return overlay;
 }
 public static void main(String[] args) {
  SDLActivity.prefs = new Prefs();
  noController();
  GameActivity activity = new GameActivity();
  TouchOverlay overlay = create(activity);
  check(SDLActivity.down == 0 && SDLActivity.up == 0, "create sends no keys");
  check(claims(overlay, A_X, A_Y), "the controls start visible without a controller");
  check(claims(overlay, MENU_X, MENU_Y), "Menu starts visible without a controller");
  resetCounts();

  overlay.onTouchEvent(event(MotionEvent.ACTION_DOWN, 0,
                            new int[] {0}, new float[] {A_X}, new float[] {A_Y}));
  overlay.onTouchEvent(event(MotionEvent.ACTION_POINTER_DOWN, 1,
                            new int[] {0, 1}, new float[] {A_X, B_X}, new float[] {A_Y, B_Y}));
  check(SDLActivity.down == 2, "the real overlay holds both buttons");
  activity.surfaceDestroyed(null);
  check(SDLActivity.down == 2 && SDLActivity.up == 2 && SDLActivity.pauses == 0,
        "surface loss releases the controls without pausing the activity");
  activity.surfaceCreated(null); activity.surfaceChanged(null,0,1280,720);
  activity.onPause(); activity.surfaceDestroyed(null);
  check(SDLActivity.up == 2, "a duplicate loss cannot release phantom keys");
  single(overlay, MotionEvent.ACTION_DOWN, A_X, A_Y);
  activity.surfaceDestroyed(null);
  check(SDLActivity.down == 3 && SDLActivity.up == 3, "a key after duplicate loss is released once");

  // A controller joining while the game runs hides the pad through the real
  // TouchControls visibility path and releases what it held.
  single(overlay, MotionEvent.ACTION_DOWN, A_X, A_Y);
  check(SDLActivity.down == 4, "the button is held before the controller arrives");
  controller();
  InputManager.listener.onInputDeviceAdded(3);
  check(SDLActivity.up == 4, "hiding releases the held key");
  check(!claims(overlay, A_X, A_Y), "a connected controller hides the touch controls");
  check(claims(overlay, MENU_X, MENU_Y), "hiding keeps Menu reachable");
  resetCounts();

  // Disconnecting brings the pad back without a restart.
  noController();
  InputManager.listener.onInputDeviceRemoved(3);
  check(claims(overlay, A_X, A_Y) && claims(overlay, MENU_X, MENU_Y),
        "disconnect shows the controls again");
  resetCounts();

  // Surface loss while hidden keeps the rule and cannot release phantom keys.
  controller();
  InputManager.listener.onInputDeviceAdded(3);
  check(!claims(overlay, A_X, A_Y), "the controller hides the controls again");
  activity.surfaceDestroyed(null);
  check(SDLActivity.up == 0, "surface loss keeps the hidden state");

  // Resume re-reads presence, for a change the app missed while backgrounded.
  noController();
  activity.onPause(); activity.onResume();
  check(claims(overlay, A_X, A_Y), "resume shows the controls again");

  // An open port menu takes every touch, then the pad returns when it closes.
  android.os.Handler.pending = null;
  activity.onResume();
  check(android.os.Handler.pending != null, "resume starts the menu poll");
  single(overlay, MotionEvent.ACTION_DOWN, A_X, A_Y);
  resetCounts();
  NativeMenu.open = true;
  android.os.Handler.runPending();
  check(SDLActivity.up == 1, "opening a menu releases the held key");
  check(!claims(overlay, A_X, A_Y), "an open menu hides the controls");
  check(!claims(overlay, MENU_X, MENU_Y), "an open menu hides Menu so touches reach it");
  check(android.os.Handler.pending != null, "the poll keeps running while the menu is open");
  NativeMenu.open = false;
  android.os.Handler.runPending();
  check(claims(overlay, A_X, A_Y) && claims(overlay, MENU_X, MENU_Y), "closing the menu restores the pad");
  activity.onPause();
  check(android.os.Handler.pending == null, "pause stops the menu poll");
  resetCounts();

  // Never hides driving controls, but preserves the route to settings.
  SDLActivity.prefs.edit().putString(TouchOverlayPolicy.KEY, TouchOverlayPolicy.NEVER).apply();
  TouchOverlay never = create(new GameActivity());
  check(!claims(never, A_X, A_Y) && claims(never, MENU_X, MENU_Y),
        "Never hides controls but keeps Menu reachable");

  // Always ignores controller presence.
  SDLActivity.prefs.edit().putString(TouchOverlayPolicy.KEY, TouchOverlayPolicy.ALWAYS).apply();
  controller();
  TouchOverlay always = create(new GameActivity());
  check(claims(always, A_X, A_Y) && claims(always, MENU_X, MENU_Y),
        "Always keeps the controls with a controller connected");
 }
}""",
        })
        with tempfile.TemporaryDirectory(prefix="lambo-activity-") as temporary:
            tree = Path(temporary)
            files = []
            for name, source in stubs.items():
                path = tree / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(source, encoding="utf-8")
                files.append(str(path))
            files.append(str(JAVA / "TouchControls.java"))
            files.append(str(JAVA / "TouchOverlay.java"))
            files.append(str(JAVA / "NativeSteering.java"))
            files.append(str(JAVA / "GameActivity.java"))
            files.append(str(JAVA / "TouchOverlayPolicy.java"))
            build = subprocess.run(["javac", "-d", str(tree), *files], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run(["java", "-cp", str(tree), "io.github.alondero.lamborghinirecomp.ActivityTest"],
                                    capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
