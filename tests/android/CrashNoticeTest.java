package io.github.alondero.lamborghinirecomp;

/** Host check: the launcher reports a crash only for the launch it started, with a hint the evidence supports. */
public final class CrashNoticeTest {
    private static final long LAUNCH = 1_765_317_600_250L;
    private static final long[] NONE = {};

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static boolean crashed(long launch, long[] reports, long[] exits) {
        return CrashNotice.crashedSince(launch, reports, exits);
    }

    public static void main(String[] args) {
        check(!crashed(0, new long[]{LAUNCH + 900}, new long[]{LAUNCH + 900}), "no recorded launch, no notice");
        check(!crashed(LAUNCH, NONE, NONE), "a normal quit leaves no crash report or crash exit");
        check(!crashed(LAUNCH, new long[]{LAUNCH - 60_000}, new long[]{LAUNCH - 60_000}),
              "a crash from an earlier launch is not reported again");
        check(crashed(LAUNCH, new long[]{LAUNCH + 500}, NONE), "a crash report written after Play");
        check(crashed(LAUNCH, new long[]{LAUNCH - 250}, NONE),
              "a report in the launch's second counts: some file systems keep whole seconds");
        check(!crashed(LAUNCH, new long[]{LAUNCH - 251}, NONE), "a report from the second before Play does not");
        check(crashed(LAUNCH, NONE, new long[]{LAUNCH + 3000}), "an Android crash record without a report");
        check(!crashed(LAUNCH, NONE, new long[]{LAUNCH - 1}), "exit records carry exact times");
        check(crashed(LAUNCH, new long[]{LAUNCH - 90_000, LAUNCH + 2000}, NONE), "any new report among old ones");

        check(CrashNotice.adreno7xx("Adreno (TM) 750"), "Adreno 750");
        check(CrashNotice.adreno7xx("Adreno (TM) 730"), "Adreno 730");
        check(!CrashNotice.adreno7xx("Adreno (TM) 650"), "Adreno 650 is not 7xx");
        check(!CrashNotice.adreno7xx("Adreno (TM) 830"), "Adreno 830 is not 7xx");
        check(!CrashNotice.adreno7xx("Mali-G715"), "Mali-G715 is not Adreno");
        check(!CrashNotice.adreno7xx(""), "unknown GPU");
        check(!CrashNotice.adreno7xx(null), "no GPU name");

        String imported = CrashNotice.message(true, "Adreno (TM) 750");
        check(imported.startsWith(CrashNotice.CLOSED), "every notice starts with the crash and the export advice");
        check(imported.contains("Use system GPU driver") && !imported.contains("Adreno 7xx"),
              "an imported driver gets the driver hint only: " + imported);
        String system7xx = CrashNotice.message(false, "Adreno (TM) 750");
        check(system7xx.startsWith(CrashNotice.CLOSED) && system7xx.contains("recent Turnip")
              && system7xx.contains("Adreno 7xx"), "system driver on Adreno 7xx: " + system7xx);
        check(CrashNotice.message(false, "Adreno (TM) 650").equals(CrashNotice.CLOSED),
              "no hint without evidence for this GPU");
        check(CrashNotice.message(false, "").equals(CrashNotice.CLOSED), "no hint when the GPU is unknown");
        System.out.println("OK");
    }
}
