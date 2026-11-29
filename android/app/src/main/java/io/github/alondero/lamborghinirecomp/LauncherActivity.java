package io.github.alondero.lamborghinirecomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.ScrollView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class LauncherActivity extends Activity {
    private static final int IMPORT_ROM = 1;
    private static final int IMPORT_DRIVER = 2;
    private static final int EXPORT_DIAGNOSTICS = 3;
    private static final String ROM = "Automobili Lamborghini (USA).z64";
    private static final String SHA256 = "cab2467684a58bc19c787423d704a961aa497629763367d9fe691172de58591c";
    private static final ExecutorService IMPORTS = Executors.newSingleThreadExecutor();
    private TextView status;
    private TextView driverInfo;
    private Button play;
    private Button select;
    private Button driver;
    private Button systemDriver;
    private Button touchControls;
    private Button diagnostics;
    private Button safeGraphics;
    private WdcSetup wdc;
    private boolean resumed;

    @Override protected void onResume() { super.onResume(); resumed = true; }
    @Override protected void onPause() { resumed = false; super.onPause(); }
    @Override protected void onDestroy() {
        if (wdc != null) wdc.close();
        super.onDestroy();
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        cleanupTemporaryFiles();
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        int padding = (int)(24 * getResources().getDisplayMetrics().density);
        layout.setPadding(padding, padding, padding, padding);
        status = new TextView(this);
        status.setTextSize(20);
        TextView title = new TextView(this);
        title.setText("Automobili Lamborghini: Recompiled");
        title.setTextSize(24);
        layout.addView(title);
        status.setAccessibilityLiveRegion(android.view.View.ACCESSIBILITY_LIVE_REGION_POLITE);
        status.setText(new File(getFilesDir(), ROM).isFile()
            ? "ROM ready. Choose Play to start."
            : "Import your own USA cartridge dump to enable Play. Touch controls and Bluetooth/USB gamepads are supported.");
        layout.addView(status);
        select = new Button(this);
        select.setText("Import ROM");
        select.setOnClickListener(v -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            startActivityForResult(intent, IMPORT_ROM);
        });
        layout.addView(select);
        play = new Button(this);
        play.setText("Play");
        play.setEnabled(new File(getFilesDir(), ROM).isFile());
        play.setOnClickListener(v -> prepare(null));
        layout.addView(play);
        wdc = new WdcSetup(this, layout, IMPORTS, this::setBusy);
        safeGraphics = new Button(this);
        safeGraphics.setText("Use low graphics settings");
        safeGraphics.setOnClickListener(v -> new AlertDialog.Builder(this)
            .setTitle("Use low graphics settings?")
            .setMessage("For a game that runs slowly or fails after changing graphics. Uses 2x original resolution and the original frame rate; disables anti-aliasing, supersampling, high-precision colour, ray-traced shadows and the developer overlay. Other readable settings are kept. The previous graphics file is backed up. Close the game first, then choose Play after saving. This cannot fix incompatible drivers or mods.")
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Save low settings", (dialog, which) -> recoverGraphics())
            .show());
        layout.addView(safeGraphics);
        driverInfo = new TextView(this);
        driverInfo.setText("GPU driver: " + DriverImport.description(this) + "\nIf graphics fail or look wrong on an Adreno device, import a Mesa Turnip driver ZIP.");
        layout.addView(driverInfo);
        driver = new Button(this);
        driver.setText("Import GPU driver ZIP");
        driver.setOnClickListener(v -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
            startActivityForResult(intent, IMPORT_DRIVER);
        });
        layout.addView(driver);
        systemDriver = new Button(this);
        systemDriver.setText("Use system GPU driver");
        systemDriver.setOnClickListener(v -> {
            try {
                DriverImport.useSystem(this);
                driverInfo.setText("GPU driver: System GPU driver\nIf graphics fail or look wrong on an Adreno device, import a Mesa Turnip driver ZIP.");
            }
            catch (Exception error) { status.setText(error.getMessage()); }
        });
        layout.addView(systemDriver);
        diagnostics = new Button(this);
        diagnostics.setText("Export diagnostics ZIP");
        diagnostics.setOnClickListener(v -> {
            Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("application/zip")
                .putExtra(Intent.EXTRA_TITLE, "lamborghini-diagnostics.zip");
            startActivityForResult(intent, EXPORT_DIAGNOSTICS);
        });
        layout.addView(diagnostics);
        // Auto, the default, is what hides the on-screen pad while a gamepad is connected.
        touchControls = new Button(this);
        touchControls.setText(TouchOverlayPolicy.label(touchControlsMode()));
        touchControls.setOnClickListener(v -> {
            setTouchControlsMode(TouchOverlayPolicy.next(touchControlsMode()));
            touchControls.setText(TouchOverlayPolicy.label(touchControlsMode()));
        });
        layout.addView(touchControls);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(layout);
        setContentView(scroll);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == WdcSetup.PICK_ROM && result == RESULT_OK && data != null && data.getData() != null) {
            wdc.prepare(data.getData());
        } else if (request == EXPORT_DIAGNOSTICS && result == RESULT_OK && data != null && data.getData() != null) {
            setBusy(true);
            status.setText("Exporting diagnostics...");
            Uri uri = data.getData();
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
        } else if (request == IMPORT_ROM && result == RESULT_OK && data != null && data.getData() != null)
            prepare(data.getData());
        else if (request == IMPORT_DRIVER && result == RESULT_OK && data != null && data.getData() != null) {
            setBusy(true);
            status.setText("Importing GPU driver…");
            Uri uri = data.getData();
            IMPORTS.execute(() -> {
                String message;
                try { message = "GPU driver ready: " + DriverImport.install(this, uri); }
                catch (Exception error) { message = "Cannot import driver: " + error.getMessage(); }
                final String resultMessage = message;
                runOnUiThread(() -> {
                    if (isFinishing() || isDestroyed()) return;
                    status.setText(resultMessage);
                    if (resultMessage.startsWith("GPU driver ready: ")) {
                        driverInfo.setText("GPU driver: " + DriverImport.description(this)
                            + "\nIf graphics fail or look wrong on an Adreno device, import a Mesa Turnip driver ZIP.");
                    }
                    setBusy(false);
                });
            });
        }
    }

    private String touchControlsMode() {
        return getSharedPreferences(TouchOverlayPolicy.STORE, MODE_PRIVATE)
            .getString(TouchOverlayPolicy.KEY, TouchOverlayPolicy.AUTO);
    }

    private void setTouchControlsMode(String mode) {
        getSharedPreferences(TouchOverlayPolicy.STORE, MODE_PRIVATE).edit()
            .putString(TouchOverlayPolicy.KEY, mode).apply();
    }

    private void setBusy(boolean busy) {
        select.setEnabled(!busy);
        play.setEnabled(!busy && new File(getFilesDir(), ROM).isFile());
        driver.setEnabled(!busy);
        systemDriver.setEnabled(!busy);
        touchControls.setEnabled(!busy);
        diagnostics.setEnabled(!busy);
        safeGraphics.setEnabled(!busy);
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
                    if (uri == null && resumed) startActivity(new Intent(this, GameActivity.class));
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
