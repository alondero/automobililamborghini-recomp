package io.github.alondero.lamborghinirecomp;

import android.content.Context;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.CopyOption;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import org.json.JSONObject;

/** The graphics.json file shared by the launcher and the running game. */
final class GraphicsFiles {
    static File configDirectory(Context context) {
        // main.cpp sets XDG_CONFIG_HOME to filesDir; lambo_paths.h appends this name.
        return new File(context.getFilesDir(), "LamborghiniRecomp");
    }

    static File configFile(File directory) {
        return new File(directory, "graphics.json");
    }

    interface MoveOperation {
        void move(Path source, Path destination, CopyOption... options) throws IOException;
    }

    static void publish(File directory, JSONObject values) throws Exception {
        publish(directory, values, Files::move);
    }

    // The move boundary lets tests exercise mounts without atomic-rename support.
    static void publish(File directory, JSONObject values, MoveOperation move) throws Exception {
        File config = configFile(directory);
        File temporary = File.createTempFile("graphics-write-", ".tmp", directory);
        try {
            Files.write(temporary.toPath(), values.toString(4).getBytes(StandardCharsets.UTF_8));
            try {
                move.move(temporary.toPath(), config.toPath(),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } catch (AtomicMoveNotSupportedException unsupported) {
                move.move(temporary.toPath(), config.toPath(), StandardCopyOption.REPLACE_EXISTING);
            }
        } finally {
            temporary.delete();
        }
    }
}
