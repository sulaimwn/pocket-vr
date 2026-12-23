package com.flatplay.lab;

import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** How far a game got, in a file the main screen shows: no cable needed. */
final class Report {
    private static File file;
    private static long started;

    private Report() {}

    static File of(File appData) { return new File(appData, "files/report.txt"); }

    static void begin(File appData) {
        file = of(appData);
        started = System.currentTimeMillis();
        file.delete();
    }

    /** For the second copy of this class, in the game's loader. */
    static void resume(File appData) {
        file = of(appData);
        started = System.currentTimeMillis();
    }

    static void step(String text) {
        Log.i("FlatPlay", text);
        if (file == null) return;
        try (FileOutputStream out = new FileOutputStream(file, true)) {
            out.write(String.format(java.util.Locale.ROOT, "%5.1fs  %s%n", (System.currentTimeMillis() - started) / 1000.0, text)
                    .getBytes(StandardCharsets.UTF_8));
        } catch (IOException ignored) {
            // Only a note.
        }
    }

    static void failure(String what, Throwable error) {
        StringWriter text = new StringWriter();
        error.printStackTrace(new PrintWriter(text));
        step(what + "\n" + text);
    }

    static String read(File appData) {
        try {
            return new String(Files.readAllBytes(of(appData).toPath()), StandardCharsets.UTF_8);
        } catch (IOException e) {
            return "";
        }
    }
}
