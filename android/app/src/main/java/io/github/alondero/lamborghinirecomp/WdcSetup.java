package io.github.alondero.lamborghinirecomp;

import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

/** Storage Access Framework adapter for the shared native WDC setup. */
final class WdcSetup {
    static final int PICK_ROM = 4;
    private static final int INVALID = 1, DISABLED = 2, ENABLED = 3; // lambo::wdc::State
    private static final int ROM_BYTES = 16 * 1024 * 1024;
    private static final String OVERVIEW =
        "58 course variants for Time Trials and Single Race. These races share Circuit 1’s record slot. "
        + "The courses use generated roads without the original scenery, textures, barriers or banking.";
    private static final String SUCCESS =
        "Courses enabled. Choose Play, then browse past the stock circuits in Time Trials or Single Race.";

    interface Progress { boolean update(int completed); }
    private static native int nativeStatus(String profile);
    private static native String nativeSetEnabled(String profile, boolean enabled);
    private static native String nativePrepare(String profile, String rom, Progress progress);

    private final LauncherActivity activity;
    private final Executor executor;
    private final Consumer<Boolean> setBusy;
    private final Button button;
    private final TextView status;
    private final String profile;
    private boolean working;
    private volatile boolean cancel;

    WdcSetup(LauncherActivity activity, LinearLayout layout, Executor executor, Consumer<Boolean> setBusy) {
        this.activity = activity;
        this.executor = executor;
        this.setBusy = setBusy;
        profile = new File(activity.getFilesDir(), "LamborghiniRecomp").getAbsolutePath();
        button = new Button(activity);
        button.setText("World Driver Championship tracks");
        button.setOnClickListener(view -> open());
        layout.addView(button);
        status = new TextView(activity);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        layout.addView(status);
        status.setText("Set up 58 extra course variants.");
        executor.execute(() -> {
            try {
                loadNative();
                int state = nativeStatus(profile);
                activity.runOnUiThread(() -> {
                    if (!activity.isDestroyed() && !working) showState(state);
                });
            } catch (LinkageError error) {
                activity.runOnUiThread(() -> status.setText("Course setup is unavailable in this build."));
            }
        });
    }

    private static void loadNative() {
        System.loadLibrary("lambo_wdc_setup");
    }

    private void showState(int state) {
        if (state == ENABLED) status.setText("Enabled.");
        else if (state == DISABLED) status.setText("Disabled. Prepared courses are saved.");
        else if (state == INVALID) status.setText("Setup needed again. Choose the USA World Driver Championship ROM.");
        else status.setText("Set up 58 extra course variants.");
    }

    void setOtherWorkBusy(boolean busy) { button.setEnabled(!busy || working); }
    void close() { cancel = true; }

    private void open() {
        if (working) {
            cancel = true;
            status.setText("Cancelling preparation…");
            return;
        }
        final int state;
        try {
            loadNative();
            state = nativeStatus(profile);
        } catch (LinkageError error) {
            status.setText("Course setup is unavailable in this build.");
            return;
        }
        boolean prepared = state == ENABLED || state == DISABLED;
        new AlertDialog.Builder(activity)
            .setTitle("World Driver Championship tracks")
            .setMessage((prepared ? "" : "Choose your North American World Driver Championship .z64 ROM.\n\n") + OVERVIEW)
            .setNegativeButton("Cancel", null)
            .setPositiveButton(state == ENABLED ? "Disable" : prepared ? "Enable" : "Choose ROM", (dialog, which) -> {
                if (prepared) changeEnabled(state == DISABLED);
                else activity.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                    .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), PICK_ROM);
            })
            .show();
    }

    void prepare(Uri uri) {
        if (working) return;
        working = true;
        cancel = false;
        button.setText("Cancel course preparation");
        setBusy.accept(true);
        status.setText("Reading World Driver Championship ROM…");
        executor.execute(() -> {
            String message;
            File temporary = null;
            try {
                temporary = File.createTempFile("wdc-import-", ".z64", activity.getCacheDir());
                try (InputStream in = activity.getContentResolver().openInputStream(uri);
                     FileOutputStream out = new FileOutputStream(temporary)) {
                    if (in == null) throw new IOException("Could not open the selected ROM.");
                    byte[] data = new byte[64 * 1024];
                    int total = 0;
                    for (int read; !cancel && (read = in.read(data)) != -1;) {
                        total += read;
                        if (total > ROM_BYTES) throw new IOException("Choose the North American World Driver Championship .z64 ROM.");
                        out.write(data, 0, read);
                    }
                }
                message = cancel ? "Course preparation cancelled." : nativePrepare(profile, temporary.getAbsolutePath(), this::progress);
                if (message.isEmpty()) message = SUCCESS;
            } catch (Exception | LinkageError error) {
                message = "Could not prepare courses. " + error.getMessage();
            } finally {
                if (temporary != null) temporary.delete();
            }
            finish(message);
        });
    }

    private boolean progress(int complete) {
        if (complete == 0 || complete % 4 == 0) {
            activity.runOnUiThread(() -> {
                if (activity.isDestroyed() || cancel) return;
                status.setText(complete == 0 ? "Validating ROM…" : "Preparing " + complete + " of 58 courses…");
            });
        }
        return !cancel;
    }

    private void changeEnabled(boolean enabled) {
        setBusy.accept(true);
        status.setText("Saving course selection…");
        executor.execute(() -> {
            try {
                String result = nativeSetEnabled(profile, enabled);
                if (result.isEmpty()) {
                    result = enabled ? SUCCESS : "Courses disabled. Choose Play to use the stock circuit list.";
                }
                finish(result);
            } catch (RuntimeException | LinkageError error) {
                finish("Could not save the course selection. " + error.getMessage());
            }
        });
    }

    private void finish(String message) {
        activity.runOnUiThread(() -> {
            if (activity.isFinishing() || activity.isDestroyed()) return;
            working = false;
            button.setText("World Driver Championship tracks");
            status.setText(message);
            setBusy.accept(false);
        });
    }
}
