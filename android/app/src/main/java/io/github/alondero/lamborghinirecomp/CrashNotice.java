package io.github.alondero.lamborghinirecomp;

import java.util.regex.Pattern;

/**
 * Decides what the launcher says when it returns after Play ended in a crash.
 * No Android dependency, so the decision is tested on a plain JVM
 * (tests/test_android_crash_notice.py).
 */
final class CrashNotice {
    static final String CLOSED = "The game closed unexpectedly. Export diagnostics before you press Play again.";
    static final String IMPORTED_DRIVER = " The imported GPU driver may not support this GPU. "
        + "Choose Use system GPU driver, or import a driver made for this GPU.";
    static final String ADRENO_7XX_SYSTEM_DRIVER = " The built-in driver on Adreno 7xx GPUs can fail to run this game. "
        + "Import a recent Turnip driver ZIP made for Adreno 7xx.";
    private static final Pattern ADRENO_7XX = Pattern.compile("\\bAdreno\\b\\D*\\b7\\d\\d\\b");

    private CrashNotice() {}

    /**
     * True when the game's crash handler wrote a report, or Android recorded a game crash,
     * during or after the launch that started at launchedAt (0: no launch recorded). A
     * normal quit writes no report and exits without a crash record. Report times are
     * file modification times, which some file systems keep in whole seconds.
     */
    static boolean crashedSince(long launchedAt, long[] reportTimes, long[] crashExitTimes) {
        if (launchedAt <= 0) return false;
        for (long time : reportTimes) if (time / 1000 >= launchedAt / 1000) return true;
        for (long time : crashExitTimes) if (time >= launchedAt) return true;
        return false;
    }

    /** gpu is the OpenGL ES renderer name, such as "Adreno (TM) 750", or empty when unknown. */
    static boolean adreno7xx(String gpu) {
        return gpu != null && ADRENO_7XX.matcher(gpu).find();
    }

    static String message(boolean importedDriver, String gpu) {
        if (importedDriver) return CLOSED + IMPORTED_DRIVER;
        if (adreno7xx(gpu)) return CLOSED + ADRENO_7XX_SYSTEM_DRIVER;
        return CLOSED;
    }
}
