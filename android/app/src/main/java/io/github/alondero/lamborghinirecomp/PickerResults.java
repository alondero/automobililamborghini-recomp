package io.github.alondero.lamborghinirecomp;

/**
 * Sends a file-picker result to the launcher action that asked for it. Every
 * picker the launcher opens uses one of these request codes, and a result that
 * is not routed here is lost without any error. No Android dependency, so the
 * routing is tested on a plain JVM (tests/test_android_launcher_results.py).
 */
final class PickerResults {
    static final int IMPORT_ROM = 1, IMPORT_DRIVER = 2, EXPORT_DIAGNOSTICS = 3, WDC_ROM = 4;

    /** The launcher's four picker-backed actions; F is the picked document. */
    interface Actions<F> {
        void importRom(F file);
        void importDriver(F file);
        void exportDiagnostics(F destination);
        void prepareTracks(F file);
    }

    private PickerResults() {}

    /** Returns false when nothing ran: the picker was cancelled, gave no document, or the code is not ours. */
    static <F> boolean deliver(int request, boolean accepted, F file, Actions<F> actions) {
        if (!accepted || file == null) return false;
        switch (request) {
            case IMPORT_ROM: actions.importRom(file); return true;
            case IMPORT_DRIVER: actions.importDriver(file); return true;
            case EXPORT_DIAGNOSTICS: actions.exportDiagnostics(file); return true;
            case WDC_ROM: actions.prepareTracks(file); return true;
            default: return false;
        }
    }
}
