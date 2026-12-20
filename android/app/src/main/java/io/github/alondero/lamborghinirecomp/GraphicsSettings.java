package io.github.alondero.lamborghinirecomp;

import android.content.Context;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import org.json.JSONException;
import org.json.JSONObject;
import org.json.JSONTokener;

/** Reads and edits the renderer settings the launcher exposes before Play. */
final class GraphicsSettings {
    static final String[] RESOLUTIONS = {"Auto", "Original2x", "Original"};
    static final String[] MSAA = {"None", "MSAA2X", "MSAA4X", "MSAA8X"};
    static final String[] REFRESH_RATES = {"Display", "Original", "Manual"};
    static final int MANUAL_MINIMUM = 20;
    static final int MANUAL_MAXIMUM = 240;

    static final class Values {
        final String resolution;
        final String msaa;
        final String refreshRate;
        final int manualRefreshRate;

        Values(String resolution, String msaa, String refreshRate, int manualRefreshRate) {
            this.resolution = resolution;
            this.msaa = msaa;
            this.refreshRate = refreshRate;
            this.manualRefreshRate = manualRefreshRate;
        }
    }

    static Values defaults() {
        return new Values("Auto", "MSAA2X", "Display", 60);
    }

    static Values read(Context context) throws Exception {
        File config = GraphicsFiles.configFile(GraphicsFiles.configDirectory(context));
        Values values = defaults();
        if (!config.exists()) return values;
        JSONObject json = readJson(config);
        return new Values(
            option(json, "res_option", values.resolution, RESOLUTIONS),
            option(json, "msaa_option", values.msaa, MSAA),
            option(json, "rr_option", values.refreshRate, REFRESH_RATES),
            manualRate(json));
    }

    static void save(Context context, Values values) throws Exception {
        requireAllowed(values.resolution, RESOLUTIONS);
        requireAllowed(values.msaa, MSAA);
        requireAllowed(values.refreshRate, REFRESH_RATES);
        if (values.manualRefreshRate < MANUAL_MINIMUM || values.manualRefreshRate > MANUAL_MAXIMUM)
            throw new Exception("Manual frame rate must be from 20 to 240");
        try (DriverImport.DriverLock lock = new DriverImport.DriverLock(context)) {
            File directory = GraphicsFiles.configDirectory(context);
            Files.createDirectories(directory.toPath());
            File config = GraphicsFiles.configFile(directory);
            JSONObject json = new JSONObject();
            if (config.exists()) json = readJson(config);
            json.put("res_option", values.resolution);
            json.put("msaa_option", values.msaa);
            json.put("rr_option", values.refreshRate);
            json.put("rr_manual_value", values.manualRefreshRate);
            GraphicsFiles.publish(directory, json);
        }
    }

    static String describe(Values values) {
        return "Resolution: " + resolutionName(values.resolution)
            + " · Anti-aliasing: " + msaaName(values.msaa)
            + " · Frame rate: " + refreshRateName(values);
    }

    private static JSONObject readJson(File config) throws Exception {
        try {
            String text = new String(Files.readAllBytes(config.toPath()), StandardCharsets.UTF_8);
            JSONTokener tokener = new JSONTokener(text);
            JSONObject parsed = new JSONObject(tokener);
            // JSONObject accepts the first object and otherwise ignores trailing
            // text. Treat that trailing data as malformed rather than discarding it.
            if (tokener.nextClean() != 0) throw new JSONException("Trailing data after graphics settings");
            return parsed;
        } catch (JSONException invalid) {
            throw new Exception("Graphics settings cannot be read; use low graphics settings first", invalid);
        }
    }

    private static String option(JSONObject json, String key, String fallback, String[] allowed) {
        Object value = json.opt(key);
        if (value instanceof String && isAllowed((String) value, allowed)) return (String) value;
        return fallback;
    }

    private static int manualRate(JSONObject json) {
        Object value = json.opt("rr_manual_value");
        if (value instanceof Number) {
            int rate = ((Number) value).intValue();
            if (rate >= MANUAL_MINIMUM && rate <= MANUAL_MAXIMUM) return rate;
        }
        return 60;
    }

    private static boolean isAllowed(String value, String[] allowed) {
        for (String choice : allowed) if (choice.equals(value)) return true;
        return false;
    }

    private static void requireAllowed(String value, String[] allowed) throws Exception {
        if (!isAllowed(value, allowed)) throw new Exception("Unsupported graphics setting " + value);
    }

    private static String resolutionName(String value) {
        if ("Original2x".equals(value)) return "2x original";
        if ("Original".equals(value)) return "Original";
        return "Automatic";
    }

    private static String msaaName(String value) {
        if ("None".equals(value)) return "Off";
        return value.replace("MSAA", "").replace("X", "x");
    }

    private static String refreshRateName(Values values) {
        if ("Manual".equals(values.refreshRate)) return "Manual, " + values.manualRefreshRate + " fps";
        return values.refreshRate;
    }
}
