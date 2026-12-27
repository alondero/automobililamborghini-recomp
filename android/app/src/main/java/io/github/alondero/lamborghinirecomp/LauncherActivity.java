package io.github.alondero.lamborghinirecomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.res.Configuration;
import android.content.res.ColorStateList;
import android.net.Uri;
import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLSurface;
import android.opengl.GLES20;
import android.os.Build;
import android.os.Bundle;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.ScrollView;
import android.widget.Spinner;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * First screen of the Android app. A rail holds the logo, the ROM state and the
 * one main action (Import ROM until a ROM is stored, Play afterwards); a list
 * holds the optional setup. Wide windows show them side by side, narrow ones stacked.
 */
public final class LauncherActivity extends Activity {
    private static final String ROM = "Automobili Lamborghini (USA).z64";
    private static final String SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c";
    private static final String TITLE = "Automobili Lamborghini: Recompiled";
    private static final String WELCOME =
        "This app does not include the game. Choose your own USA cartridge dump (.z64, .v64 or .n64). "
        + "It is checked and copied into this app.";
    private static final String NO_PICKER =
        "Android's file picker (the Files app) is missing or turned off. Turn it on in Android settings, then try again.";
    private static final ExecutorService IMPORTS = Executors.newSingleThreadExecutor();
    // When Play last started the game, kept across launcher restarts: Android may end the
    // launcher's process while the game runs in its own.
    private static final String LAUNCHES = "launches";
    private static final String LAUNCHED_AT = "game_launched_at";
    private static volatile String gpu;
    private LauncherUi ui;
    private LinearLayout rail;
    private LinearLayout list;
    private ImageView logo;
    private TextView romState;
    private TextView status;
    private ProgressBar progress;
    private Button play;
    private Button select;
    private final Button[] touchChoices = new Button[TouchOverlayPolicy.MODES.length];
    private TextView touchSummary;
    private LauncherUi.Row graphics;
    private LauncherUi.Row driver;
    private LauncherUi.Row systemDriver;
    private LauncherUi.Row diagnostics;
    private LauncherUi.Row safeGraphics;
    private LauncherUi.Row reimport;
    private WdcSetup wdc;
    private boolean busy;
    private boolean resumed;
    // The launch whose crash this screen has already reported. A later result, such as a
    // finished export, then keeps the status line.
    private long reportedLaunch;
    private int insetLeft, insetTop, insetRight, insetBottom;

    @Override protected void onResume() { super.onResume(); resumed = true; showGraphicsSettings(); checkLastLaunch(); }
    @Override protected void onPause() { resumed = false; super.onPause(); }
    @Override protected void onDestroy() {
        if (wdc != null) wdc.close();
        super.onDestroy();
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        setTitle(TITLE);
        drawBehindSystemBars();
        cleanupTemporaryFiles();
        ui = new LauncherUi(this);
        buildRail();
        buildList();
        showRomState();
        showDriver();
        showGraphicsSettings();
        showTouchControls();
        arrange();
        // For a gamepad or keyboard, start on the main action.
        (hasRom() ? play : select).requestFocus();
    }

    // The manifest keeps this activity across rotation and resizing.
    @Override public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        arrange();
    }

    // Android 15 always draws under the system bars. Ask for the same on older
    // versions, so pad() is the only place that keeps content clear of them.
    @SuppressWarnings("deprecation")
    private void drawBehindSystemBars() {
        if (Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        else getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        PickerResults.deliver(request, result == RESULT_OK, data == null ? null : data.getData(),
            new PickerResults.Actions<Uri>() {
                @Override public void importRom(Uri file) { prepare(file); }
                @Override public void importDriver(Uri file) { LauncherActivity.this.importDriver(file); }
                @Override public void exportDiagnostics(Uri destination) { LauncherActivity.this.exportDiagnostics(destination); }
                @Override public void prepareTracks(Uri file) { wdc.prepare(file); }
            });
    }

    private void exportDiagnostics(Uri uri) {
        setBusy(true);
        status.setText("Exporting diagnostics...");
        IMPORTS.execute(() -> {
            String message;
            try (java.io.OutputStream output = getContentResolver().openOutputStream(uri, "wt")) {
                if (output == null) throw new java.io.IOException("Cannot open destination");
                GameDiagnostics.write(this, output);
                message = "Diagnostics saved. Attach the ZIP to your bug report.";
            } catch (Exception error) {
                message = "Could not export diagnostics: " + error.getMessage();
            }
            final String resultMessage = message;
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) return;
                status.setText(resultMessage);
                setBusy(false);
            });
        });
    }

    private void importDriver(Uri uri) {
        setBusy(true);
        status.setText("Importing GPU driver\u2026");
        IMPORTS.execute(() -> {
            String message;
            boolean installed = false;
            try {
                message = "GPU driver ready: " + DriverImport.install(this, uri);
                installed = true;
            }
            catch (Exception error) { message = "Cannot import driver: " + error.getMessage(); }
            final String resultMessage = message;
            final boolean changed = installed;
            runOnUiThread(() -> {
                if (changed) forgetLaunch();
                if (isFinishing() || isDestroyed()) return;
                status.setText(resultMessage);
                // Shows the new driver's name and reveals Use system GPU driver.
                showDriver();
                setBusy(false);
            });
        });
    }

    private boolean hasRom() { return new File(getFilesDir(), ROM).isFile(); }

    private void buildRail() {
        rail = new LinearLayout(this);
        rail.setOrientation(LinearLayout.VERTICAL);
        rail.setGravity(Gravity.CENTER_HORIZONTAL);

        logo = new ImageView(this);
        logo.setImageResource(R.drawable.launcher_logo);
        // The window title already names the app; the art adds nothing for a screen reader.
        logo.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        rail.addView(logo);

        romState = ui.eyebrow("", LauncherUi.GIALLO);
        romState.setGravity(Gravity.CENTER_HORIZONTAL);
        romState.setPadding(0, ui.dp(16), 0, 0);
        rail.addView(romState, fullWidth());

        // Every result and error is reported here.
        status = ui.text("", 15, LauncherUi.INK, false);
        status.setGravity(Gravity.CENTER_HORIZONTAL);
        status.setPadding(0, ui.dp(8), 0, 0);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        rail.addView(status, fullWidth());

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setIndeterminate(true);
        progress.setIndeterminateTintList(ColorStateList.valueOf(LauncherUi.GIALLO));
        progress.setVisibility(View.INVISIBLE);
        rail.addView(progress, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, ui.dp(20)));

        select = ui.primaryButton("Import ROM");
        select.setOnClickListener(v -> pickRom());
        rail.addView(select, fullWidth());
        play = ui.primaryButton("Play");
        play.setOnClickListener(v -> prepare(null));
        rail.addView(play, fullWidth());
    }

    private void buildList() {
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);

        list.addView(ui.sectionHeading("Controls"));
        LinearLayout touch = new LinearLayout(this);
        touch.setOrientation(LinearLayout.VERTICAL);
        touch.setPadding(ui.dp(20), ui.dp(6), ui.dp(20), ui.dp(16));
        touch.addView(ui.text("Touch controls", 17, LauncherUi.INK, true));
        LinearLayout choices = ui.choiceGroup();
        for (int i = 0; i < touchChoices.length; i++) {
            final String mode = TouchOverlayPolicy.MODES[i];
            touchChoices[i] = ui.choiceButton(TouchOverlayPolicy.name(mode));
            touchChoices[i].setContentDescription("Touch controls: " + TouchOverlayPolicy.name(mode));
            touchChoices[i].setOnClickListener(v -> {
                getSharedPreferences(TouchOverlayPolicy.STORE, MODE_PRIVATE).edit()
                    .putString(TouchOverlayPolicy.KEY, mode).apply();
                showTouchControls();
            });
            choices.addView(touchChoices[i], new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        }
        LinearLayout.LayoutParams choicesPlace = fullWidth();
        choicesPlace.topMargin = ui.dp(10);
        touch.addView(choices, choicesPlace);
        touchSummary = ui.text("", 14, LauncherUi.MUTED, false);
        touchSummary.setPadding(0, ui.dp(10), 0, 0);
        touchSummary.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        touch.addView(touchSummary);
        TextView gamepads = ui.text("Bluetooth and USB gamepads work without setup.", 14, LauncherUi.MUTED, false);
        gamepads.setPadding(0, ui.dp(4), 0, 0);
        touch.addView(gamepads);
        list.addView(touch);
        list.addView(ui.divider());

        list.addView(ui.sectionHeading("Graphics"));
        graphics = ui.row("Graphics settings", "Resolution, anti-aliasing and frame rate used at the next game start.");
        graphics.setOnClickListener(v -> showGraphicsDialog());
        list.addView(graphics);
        list.addView(ui.divider());

        list.addView(ui.sectionHeading("Extra tracks"));
        wdc = new WdcSetup(this, ui, list, IMPORTS, this::setBusy);
        list.addView(ui.divider());

        list.addView(ui.sectionHeading("If something goes wrong"));
        safeGraphics = ui.row("Use low graphics settings", "For a game that runs slowly or fails after a graphics change.");
        safeGraphics.setOnClickListener(v -> new AlertDialog.Builder(this)
            .setTitle("Use low graphics settings?")
            .setMessage("For a game that runs slowly or fails after changing graphics. Uses 2x original resolution and the original frame rate; disables anti-aliasing, supersampling, high-precision colour, ray-traced shadows and the developer overlay. Other readable settings are kept. The previous graphics file is backed up. Close the game first, then choose Play after saving. This cannot fix incompatible drivers or mods.")
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Save low settings", (dialog, which) -> recoverGraphics())
            .show());
        list.addView(safeGraphics);
        list.addView(ui.divider());
        driver = ui.row("Import GPU driver ZIP", "");
        driver.setOnClickListener(v -> openFile(PickerResults.IMPORT_DRIVER));
        list.addView(driver);
        list.addView(ui.divider());
        systemDriver = ui.row("Use system GPU driver", "Go back to the driver that came with this device.");
        systemDriver.setOnClickListener(v -> {
            try {
                DriverImport.useSystem(this);
                forgetLaunch();
                status.setText("Using the system GPU driver.");
                showDriver();
            }
            catch (Exception error) { status.setText(error.getMessage()); }
        });
        list.addView(systemDriver);
        list.addView(ui.divider());
        diagnostics = ui.row("Export diagnostics ZIP", "Save the logs to attach to a bug report. Export before you choose Play again.");
        diagnostics.setOnClickListener(v -> {
            Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("application/zip")
                .putExtra(Intent.EXTRA_TITLE, "lamborghini-diagnostics.zip");
            if (!startPicker(intent, PickerResults.EXPORT_DIAGNOSTICS)) status.setText(NO_PICKER);
        });
        list.addView(diagnostics);
        list.addView(ui.divider());
        reimport = ui.row("Import ROM again", "Replace the stored game file with a new copy of your USA dump.");
        reimport.setOnClickListener(v -> pickRom());
        list.addView(reimport);
        list.addView(ui.divider());

        String version = "";
        try { version = "Version " + getPackageManager().getPackageInfo(getPackageName(), 0).versionName + ". "; }
        catch (Exception ignored) { }
        TextView storage = ui.text(version + "Saves and settings are kept in this app’s storage. "
            + "Uninstalling the app removes them.", 13, LauncherUi.MUTED, false);
        storage.setPadding(ui.dp(20), ui.dp(24), ui.dp(20), 0);
        list.addView(storage);
        TextView credit = ui.eyebrow("Fan art by Pooterman", LauncherUi.MUTED);
        credit.setPadding(ui.dp(20), ui.dp(12), ui.dp(20), ui.dp(28));
        list.addView(credit);
    }

    private LinearLayout.LayoutParams fullWidth() {
        return new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
    }

    private static void detach(View view) {
        if (view.getParent() instanceof ViewGroup) ((ViewGroup) view.getParent()).removeView(view);
    }

    private ScrollView scrolling(View content) {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(content);
        return scroll;
    }

    /** Places the rail beside the list in a wide window, above it in a narrow one. */
    private void arrange() {
        Configuration configuration = getResources().getConfiguration();
        int width = configuration.screenWidthDp, height = configuration.screenHeightDp;
        boolean wide = width >= 600 && width > height || width >= 840;
        View focused = getCurrentFocus();
        detach(rail);
        detach(list);

        int art = wide ? Math.max(96, Math.min(220, Math.round(height * 0.42f))) : 176;
        logo.setLayoutParams(new LinearLayout.LayoutParams(ui.dp(art), ui.dp(art)));
        rail.setBackground(ui.railBackground(ui.dp(art * 1.5f)));
        rail.setGravity(wide ? Gravity.CENTER : Gravity.CENTER_HORIZONTAL);

        View content;
        if (wide) {
            LinearLayout panes = new LinearLayout(this);
            panes.setOrientation(LinearLayout.HORIZONTAL);
            int railWidth = Math.min(420, Math.round(width * 0.42f));
            panes.addView(scrolling(rail), new LinearLayout.LayoutParams(ui.dp(railWidth), LinearLayout.LayoutParams.MATCH_PARENT));
            View edge = new View(this);
            edge.setBackgroundColor(LauncherUi.LINE);
            panes.addView(edge, new LinearLayout.LayoutParams(Math.max(1, ui.dp(1)), LinearLayout.LayoutParams.MATCH_PARENT));
            panes.addView(scrolling(list), new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
            content = panes;
        } else {
            LinearLayout column = new LinearLayout(this);
            column.setOrientation(LinearLayout.VERTICAL);
            column.addView(rail, fullWidth());
            column.addView(ui.divider());
            column.addView(list, fullWidth());
            content = scrolling(column);
        }
        content.setBackgroundColor(LauncherUi.GROUND);
        // Android 15 draws under the system bars; keep content clear of them and of cutouts.
        content.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets bars = insets.getInsets(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                insetLeft = bars.left; insetTop = bars.top; insetRight = bars.right; insetBottom = bars.bottom;
            } else {
                insetLeft = insets.getSystemWindowInsetLeft(); insetTop = insets.getSystemWindowInsetTop();
                insetRight = insets.getSystemWindowInsetRight(); insetBottom = insets.getSystemWindowInsetBottom();
            }
            pad(wide);
            return insets;
        });
        pad(wide);
        setContentView(content);
        if (focused != null) focused.requestFocus();
    }

    private void pad(boolean wide) {
        int edge = ui.dp(24);
        if (wide) {
            rail.setPadding(edge + insetLeft, edge + insetTop, edge, edge + insetBottom);
            list.setPadding(0, insetTop, insetRight, insetBottom);
        } else {
            rail.setPadding(edge + insetLeft, edge + insetTop, edge + insetRight, edge);
            list.setPadding(insetLeft, 0, insetRight, insetBottom);
        }
    }

    private void pickRom() { openFile(PickerResults.IMPORT_ROM); }

    /**
     * Some TV boxes and handhelds ship without the system document picker, and
     * starting it there throws: say so instead of closing the app. Do not fall
     * back to ACTION_GET_CONTENT. Android's photo picker answers it, looks for
     * the same missing picker and restarts itself forever on a black screen.
     */
    void openFile(int request) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        if (!startPicker(intent, request)) status.setText(NO_PICKER);
    }

    private boolean startPicker(Intent intent, int request) {
        try {
            startActivityForResult(intent, request);
            return true;
        } catch (ActivityNotFoundException missing) {
            return false;
        }
    }

    /** First run shows one action, Import ROM. Once a ROM is stored it becomes Play. */
    private void showRomState() {
        boolean rom = hasRom();
        romState.setText(rom ? "USA ROM verified" : "Add your game to start");
        romState.setTextColor(rom ? LauncherUi.READY : LauncherUi.GIALLO);
        if (status.length() == 0) status.setText(rom ? "ROM ready. Choose Play to start." : WELCOME);
        select.setVisibility(rom ? View.GONE : View.VISIBLE);
        play.setVisibility(rom ? View.VISIBLE : View.GONE);
        reimport.setVisibility(rom ? View.VISIBLE : View.GONE);
        select.setEnabled(!busy);
        play.setEnabled(!busy && rom);
    }

    private void showDriver() {
        driver.detail.setText("In use: " + DriverImport.description(this)
            + ". For Qualcomm Adreno GPUs only, not Mali or others. If graphics fail or look wrong,"
            + " import a Mesa Turnip driver ZIP made for your GPU. Adreno 7xx needs a recent Turnip build.");
        systemDriver.setVisibility(DriverImport.imported(this) ? View.VISIBLE : View.GONE);
    }

    // Auto, the default, is what hides the on-screen pad while a gamepad is connected.
    private void showTouchControls() {
        String mode = TouchOverlayPolicy.normalize(getSharedPreferences(TouchOverlayPolicy.STORE, MODE_PRIVATE)
            .getString(TouchOverlayPolicy.KEY, TouchOverlayPolicy.AUTO));
        for (int i = 0; i < touchChoices.length; i++) touchChoices[i].setSelected(TouchOverlayPolicy.MODES[i].equals(mode));
        touchSummary.setText(TouchOverlayPolicy.summary(mode));
    }

    private void showGraphicsSettings() {
        try {
            graphics.setState(GraphicsSettings.describe(GraphicsSettings.read(this)));
        } catch (Exception error) {
            graphics.setState("Cannot read current settings. Use low graphics settings first, or repair graphics.json.");
        }
    }

    private Spinner graphicsSpinner(String[] labels, String[] keys, String selected, String description) {
        Spinner spinner = new Spinner(this);
        ArrayAdapter<String> adapter = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, labels);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        spinner.setAdapter(adapter);
        int index = 0;
        for (int i = 0; i < keys.length; i++) if (keys[i].equals(selected)) index = i;
        spinner.setSelection(index);
        spinner.setContentDescription(description);
        return spinner;
    }

    private void addGraphicsField(LinearLayout form, String label, View field) {
        TextView text = ui.text(label, 15, LauncherUi.INK, true);
        text.setPadding(0, ui.dp(10), 0, ui.dp(4));
        form.addView(text, fullWidth());
        form.addView(field, fullWidth());
    }

    private void showGraphicsDialog() {
        final GraphicsSettings.Values current;
        try {
            current = GraphicsSettings.read(this);
        } catch (Exception error) {
            status.setText(error.getMessage());
            return;
        }

        String[] resolutionLabels = {"Automatic (follow display)", "2x original", "Original"};
        String[] msaaLabels = {"Off", "2x", "4x", "8x"};
        String[] refreshLabels = {"Display", "Original", "Manual"};
        Spinner resolution = graphicsSpinner(resolutionLabels, GraphicsSettings.RESOLUTIONS, current.resolution, "Resolution");
        Spinner msaa = graphicsSpinner(msaaLabels, GraphicsSettings.MSAA, current.msaa, "Anti-aliasing");
        Spinner refreshRate = graphicsSpinner(refreshLabels, GraphicsSettings.REFRESH_RATES, current.refreshRate, "Frame rate");
        EditText manualRate = new EditText(this);
        manualRate.setInputType(InputType.TYPE_CLASS_NUMBER);
        manualRate.setText(String.valueOf(current.manualRefreshRate));
        manualRate.setContentDescription("Manual frame rate");

        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(ui.dp(24), ui.dp(8), ui.dp(24), 0);
        addGraphicsField(form, "Resolution", resolution);
        addGraphicsField(form, "MS anti-aliasing", msaa);
        addGraphicsField(form, "Frame rate", refreshRate);
        addGraphicsField(form, "Manual frame rate, 20-240 fps (used only for Manual)", manualRate);

        ScrollView scroll = new ScrollView(this);
        scroll.addView(form);
        AlertDialog dialog = new AlertDialog.Builder(this)
            .setTitle("Graphics settings")
            .setView(scroll)
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Save", null)
            .create();
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String refresh = GraphicsSettings.REFRESH_RATES[refreshRate.getSelectedItemPosition()];
            int manual;
            try {
                manual = Integer.parseInt(manualRate.getText().toString().trim());
            } catch (NumberFormatException invalid) {
                manualRate.setError("Enter a whole number from 20 to 240");
                return;
            }
            if (manual < GraphicsSettings.MANUAL_MINIMUM || manual > GraphicsSettings.MANUAL_MAXIMUM) {
                manualRate.setError("Enter a frame rate from 20 to 240");
                return;
            }
            dialog.dismiss();
            saveGraphicsSettings(new GraphicsSettings.Values(
                GraphicsSettings.RESOLUTIONS[resolution.getSelectedItemPosition()],
                GraphicsSettings.MSAA[msaa.getSelectedItemPosition()],
                refresh,
                manual));
        });
    }

    private void saveGraphicsSettings(GraphicsSettings.Values values) {
        setBusy(true);
        status.setText("Saving graphics settings...");
        IMPORTS.execute(() -> {
            String message;
            try {
                GraphicsSettings.save(this, values);
                message = "Graphics settings saved. They are used at the next game start.";
            } catch (Exception error) {
                message = "Could not save graphics settings: " + error.getMessage();
            }
            final String resultMessage = message;
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) return;
                status.setText(resultMessage);
                showGraphicsSettings();
                setBusy(false);
            });
        });
    }

    private void setBusy(boolean busy) {
        this.busy = busy;
        progress.setVisibility(busy ? View.VISIBLE : View.INVISIBLE);
        showRomState();
        for (Button choice : touchChoices) {
            choice.setEnabled(!busy);
            choice.setAlpha(busy ? LauncherUi.DISABLED : 1f);
        }
        graphics.setEnabled(!busy);
        driver.setEnabled(!busy);
        systemDriver.setEnabled(!busy);
        diagnostics.setEnabled(!busy);
        safeGraphics.setEnabled(!busy);
        reimport.setEnabled(!busy);
        wdc.setOtherWorkBusy(busy);
    }

    private void recoverGraphics() {
        setBusy(true);
        status.setText("Saving low graphics settings...");
        IMPORTS.execute(() -> {
            String message;
            try {
                GraphicsRecovery.apply(this);
                message = "Low graphics settings saved. Choose Play to try again.";
            } catch (Exception error) {
                message = "Could not save graphics settings: " + error.getMessage();
            }
            final String resultMessage = message;
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) return;
                status.setText(resultMessage);
                showGraphicsSettings();
                setBusy(false);
            });
        });
    }

    private void prepare(Uri uri) {
        setBusy(true);
        status.setText(uri == null ? "Preparing game…" : "Validating ROM…");
        IMPORTS.execute(() -> {
            try {
                if (uri != null) importRom(uri);
                ensureAssets();
                runOnUiThread(() -> {
                    if (isFinishing() || isDestroyed()) return;
                    setBusy(false);
                    status.setText(uri == null && resumed
                        ? "Starting game... Saves are kept in this app’s storage."
                        : "ROM ready. Choose Play to start. Saves are kept in this app’s storage.");
                    // Import is a setup step; only the explicit Play action starts the game.
                    if (uri == null && resumed) {
                        recordLaunch();
                        startActivity(new Intent(this, GameActivity.class));
                    }
                });
            } catch (Exception error) {
                runOnUiThread(() -> {
                    if (isFinishing() || isDestroyed()) return;
                    status.setText("Could not start: " + error.getMessage());
                    setBusy(false);
                });
            }
        });
    }

    private void recordLaunch() {
        getSharedPreferences(LAUNCHES, MODE_PRIVATE).edit().putLong(LAUNCHED_AT, System.currentTimeMillis()).apply();
    }

    // A crash with the previous driver says nothing about the new one.
    private void forgetLaunch() {
        getSharedPreferences(LAUNCHES, MODE_PRIVATE).edit().remove(LAUNCHED_AT).apply();
    }

    /** Replaces the status line once when the last Play ended in a crash. Changes no setting. */
    private void checkLastLaunch() {
        final long launchedAt = getSharedPreferences(LAUNCHES, MODE_PRIVATE).getLong(LAUNCHED_AT, 0);
        if (launchedAt == 0 || launchedAt == reportedLaunch || busy) return;
        IMPORTS.execute(() -> {
            if (!CrashNotice.crashedSince(launchedAt, GameDiagnostics.crashReportTimes(this),
                                          GameDiagnostics.crashExitTimes(this))) return;
            boolean imported = DriverImport.imported(this);
            String message = CrashNotice.message(imported, imported ? "" : gpuName());
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed() || busy || launchedAt == reportedLaunch
                    || getSharedPreferences(LAUNCHES, MODE_PRIVATE).getLong(LAUNCHED_AT, 0) != launchedAt) return;
                reportedLaunch = launchedAt;
                status.setText(message);
            });
        });
    }

    /** The GPU's OpenGL ES renderer name, such as "Adreno (TM) 750"; empty when unknown. Call on a worker. */
    private static String gpuName() {
        if (gpu != null) return gpu;
        String name = "";
        // The display stays initialized: the UI renderer may share it in this process.
        EGLDisplay display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
        int[] version = new int[2];
        if (display != EGL14.EGL_NO_DISPLAY && EGL14.eglInitialize(display, version, 0, version, 1)) {
            EGLConfig[] configs = new EGLConfig[1];
            int[] count = new int[1];
            int[] wanted = {EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                            EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT, EGL14.EGL_NONE};
            if (EGL14.eglChooseConfig(display, wanted, 0, configs, 0, 1, count, 0) && count[0] > 0) {
                EGLContext context = EGL14.eglCreateContext(display, configs[0], EGL14.EGL_NO_CONTEXT,
                    new int[]{EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE}, 0);
                EGLSurface surface = EGL14.eglCreatePbufferSurface(display, configs[0],
                    new int[]{EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE}, 0);
                if (context != EGL14.EGL_NO_CONTEXT && surface != EGL14.EGL_NO_SURFACE
                    && EGL14.eglMakeCurrent(display, surface, surface, context)) {
                    String renderer = GLES20.glGetString(GLES20.GL_RENDERER);
                    if (renderer != null) name = renderer;
                    EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
                }
                if (surface != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(display, surface);
                if (context != EGL14.EGL_NO_CONTEXT) EGL14.eglDestroyContext(display, context);
            }
        }
        gpu = name;
        return name;
    }

    private void importRom(Uri uri) throws Exception {
        File temporary = File.createTempFile("rom-import-", ".tmp", getFilesDir());
        try {
            // Bound the copy before allocating or hashing: the supported ROM is 4 MiB.
            try (InputStream input = getContentResolver().openInputStream(uri);
                 FileOutputStream output = new FileOutputStream(temporary)) {
                if (input == null) throw new Exception("Cannot open selected file");
                byte[] buffer = new byte[16384];
                int total = 0, count;
                while ((count = input.read(buffer)) != -1) {
                    total += count;
                    if (total > 4194304) throw new Exception("Expected the 4 MiB USA ROM");
                    output.write(buffer, 0, count);
                }
                if (total != 4194304) throw new Exception("Expected the 4 MiB USA ROM");
            }
            byte[] bytes = Files.readAllBytes(temporary.toPath());
            // Accept the usual z64, v64 and n64 byte orders, then validate all bytes.
            if ((bytes[0] & 255) == 0x37) {
                for (int i = 0; i < bytes.length; i += 2) {
                    byte value = bytes[i]; bytes[i] = bytes[i + 1]; bytes[i + 1] = value;
                }
            } else if ((bytes[0] & 255) == 0x40) {
                for (int i = 0; i < bytes.length; i += 4) {
                    byte a = bytes[i], b = bytes[i + 1];
                    bytes[i] = bytes[i + 3]; bytes[i + 1] = bytes[i + 2];
                    bytes[i + 2] = b; bytes[i + 3] = a;
                }
            }
            StringBuilder hash = new StringBuilder();
            for (byte value : MessageDigest.getInstance("SHA-256").digest(bytes))
                hash.append(String.format(java.util.Locale.ROOT, "%02x", value & 255));
            if (!SHA256.equals(hash.toString())) throw new Exception("This is not the supported USA ROM");
            Files.write(temporary.toPath(), bytes);
            Files.move(temporary.toPath(), new File(getFilesDir(), ROM).toPath(),
                       StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            temporary.delete();
        }
    }

    private void copyAsset(String path, File root) throws Exception {
        String[] children = getAssets().list(path);
        File destination = new File(root, path);
        if (children != null && children.length > 0) {
            if (!destination.isDirectory() && !destination.mkdirs()) throw new Exception("Cannot create assets directory");
            for (String child : children) copyAsset(path + "/" + child, root);
        } else {
            try (InputStream input = getAssets().open(path)) {
                File parent = destination.getParentFile();
                if (parent != null && !parent.isDirectory() && !parent.mkdirs())
                    throw new Exception("Cannot create asset directory");
                Files.copy(input, destination.toPath(), StandardCopyOption.REPLACE_EXISTING);
            }
        }
    }

    private void ensureAssets() throws Exception {
        ensureAssets(getFilesDir());
    }

    // Device regression checks use an empty cache directory with the same
    // packaged AssetManager, without touching the player's extracted files.
    void ensureAssets(File files) throws Exception {
        final String version = Integer.toString(getPackageManager().getPackageInfo(getPackageName(), 0).versionCode);
        File marker = new File(files, "assets/.assets-version");
        File expected = new File(files, "assets/LatoLatin-Regular.ttf");
        File expectedSyms = new File(files, "lamborghini.syms.toml");
        if (marker.isFile() && expected.isFile() && expectedSyms.isFile()
            && version.equals(new String(Files.readAllBytes(marker.toPath()), StandardCharsets.UTF_8))) return;

        File stage = Files.createTempDirectory(files.toPath(), "assets-stage-").toFile();
        File stagedAssets = new File(stage, "assets");
        File stagedSyms = new File(stage, "lamborghini.syms.toml");
        File destinationAssets = new File(files, "assets");
        File destinationSyms = new File(files, "lamborghini.syms.toml");
        File backupAssets = new File(files, "assets-old-" + System.nanoTime());
        try {
            copyAsset("assets", stage);
            copyAsset("lamborghini.syms.toml", stage);
            if (destinationAssets.exists()) moveAtomically(destinationAssets, backupAssets, false);
            moveAtomically(stagedAssets, destinationAssets, false);
            moveAtomically(stagedSyms, destinationSyms, true);
            Files.write(new File(destinationAssets, ".assets-version").toPath(),
                        version.getBytes(StandardCharsets.UTF_8));
            deleteTree(backupAssets);
        } catch (Exception error) {
            if (!destinationAssets.exists() && backupAssets.exists()) {
                try { moveAtomically(backupAssets, destinationAssets, false); }
                catch (Exception ignored) { }
            }
            throw error;
        } finally {
            deleteTree(stage);
            deleteTree(backupAssets);
        }
    }

    private static void moveAtomically(File source, File destination, boolean replace) throws Exception {
        if (!source.exists()) throw new Exception("Missing staged asset " + source.getName());
        try {
            if (replace) Files.move(source.toPath(), destination.toPath(),
                                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            else Files.move(source.toPath(), destination.toPath(), StandardCopyOption.ATOMIC_MOVE);
        } catch (java.nio.file.AtomicMoveNotSupportedException unsupported) {
            if (replace) Files.move(source.toPath(), destination.toPath(), StandardCopyOption.REPLACE_EXISTING);
            else Files.move(source.toPath(), destination.toPath());
        }
    }

    private void cleanupTemporaryFiles() {
        GraphicsRecovery.cleanupTemporaryFiles(this);
        File[] files = getFilesDir().listFiles();
        if (files == null) return;
        for (File file : files) {
            String name = file.getName();
            if (name.startsWith("rom-import-") || name.startsWith("assets-stage-")
                || name.startsWith("assets-old-")) deleteTree(file);
        }
    }

    private static void deleteTree(File file) {
        if (file == null || !file.exists()) return;
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children != null) for (File child : children) deleteTree(child);
        }
        if (!file.delete()) android.util.Log.w("Lamborghini", "Could not remove temporary file " + file);
    }
}
