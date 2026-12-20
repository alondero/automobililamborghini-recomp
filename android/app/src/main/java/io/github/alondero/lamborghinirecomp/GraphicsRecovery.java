package io.github.alondero.lamborghinirecomp;

import android.content.Context;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import org.json.JSONObject;
import org.json.JSONException;

/** Pre-renderer recovery; shares the driver's cross-process game lock. */
final class GraphicsRecovery {
    static void apply(Context context) throws Exception {
        apply(context, Files::move);
    }

    static void apply(Context context, GraphicsFiles.MoveOperation move) throws Exception {
        try (DriverImport.DriverLock lock = new DriverImport.DriverLock(context)) {
            File directory = GraphicsFiles.configDirectory(context);
            Files.createDirectories(directory.toPath());
            removeTemporaryFiles(directory);
            applyToDirectory(directory, move);
        }
    }

    static void cleanupTemporaryFiles(Context context) {
        // Never delete another recovery's in-flight file, including across processes.
        try (DriverImport.DriverLock lock = new DriverImport.DriverLock(context)) {
            removeTemporaryFiles(GraphicsFiles.configDirectory(context));
        } catch (Exception error) {
            android.util.Log.w("Lamborghini", "Graphics recovery cleanup deferred", error);
        }
    }

    private static void removeTemporaryFiles(File directory) throws IOException {
        File[] files = directory.listFiles();
        if (files == null) return;
        for (File file : files) {
            String name = file.getName();
            if (file.isFile() && (name.startsWith("graphics-recovery-") || name.startsWith("graphics-write-")) && name.endsWith(".tmp"))
                Files.deleteIfExists(file.toPath());
        }
    }

    // The caller holds the game lock through backup and publication.
    private static void applyToDirectory(File directory, GraphicsFiles.MoveOperation move) throws Exception {
        File config = new File(directory, "graphics.json");
        JSONObject values = new JSONObject();
        if (config.exists()) {
            byte[] previous = Files.readAllBytes(config.toPath());
            // Preserve the exact original, including malformed JSON, before replacing it.
            Files.write(new File(directory, "graphics-before-recovery.json").toPath(), previous);
            try { values = new JSONObject(new String(previous, StandardCharsets.UTF_8)); }
            catch (JSONException invalid) { /* Recover defaults; original is in the backup. */ }
        }
        values.put("res_option", "Original2x");
        values.put("msaa_option", "None");
        values.put("rr_option", "Original");
        values.put("hpfb_option", "Off");
        values.put("ds_option", 1);
        values.put("developer_mode", false);
        values.put("rt_shadows", false);
        GraphicsFiles.publish(directory, values, move);
    }
}
