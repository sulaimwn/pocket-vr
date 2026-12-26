package com.flatplay.lab;

import android.content.Context;
import android.content.Intent;
import android.system.ErrnoException;
import android.system.Os;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * The process the game runs in, noted down by itself: Android's own list leaves
 * out a game that hangs, and says nothing about one that is still being ended.
 */
final class Running {
    private Running() {}

    private static File file(File appData) { return new File(appData, "files/game.pid"); }

    private static File over(File appData) { return new File(appData, "files/game.over"); }

    /** Its screen is gone; the process follows in a moment. */
    static void end(File appData) {
        try {
            over(appData).createNewFile();
        } catch (IOException ignored) {
            // Then it counts as running until it is gone.
        }
    }

    // Android starts a screen once more when its process ends before the player saw it, without a pause and without an end. So a process
    // that nobody asked for, soon after one that got no further, is not begun.
    static final String IN_FRONT = "the game's screen is in front";
    private static File asked(File appData) { return new File(appData, "files/game.asked"); }
    /** The next process is one that the library or the game itself wants. */
    static void ask(File appData) { note(asked(appData)); }
    static boolean repeats(File appData) {
        boolean wanted = asked(appData).delete();
        return !wanted && last(appData) != 0 && System.currentTimeMillis() - since(appData) < 15_000 && !Report.read(appData).contains(IN_FRONT);
    }

    private static File anew_(File appData) { return new File(appData, "files/game.anew"); }
    /** The game wants to be started again, by the library. Only this app can write such a note, and anybody could call the library. */
    static void anew(File appData) { note(anew_(appData)); }
    static boolean isAnew(File appData) { return anew_(appData).delete(); }

    private static void note(File file) {
        try {
            file.createNewFile();
        } catch (IOException ignored) {
            // Then it was not asked.
        }
    }

    static void begin(File appData) {
        over(appData).delete();
        try {
            String self = new File("/proc/self").getCanonicalFile().getName();
            Files.write(file(appData).toPath(), self.getBytes(StandardCharsets.UTF_8));
        } catch (IOException ignored) {
            // Then it can only be found in Android's list.
        }
    }

    /** The last game's process, whether or not it is still there; 0 for none. */
    static int last(File appData) {
        try {
            return Integer.parseInt(new String(Files.readAllBytes(file(appData).toPath()), StandardCharsets.UTF_8).trim());
        } catch (IOException | NumberFormatException e) {
            return 0;
        }
    }

    /** When the last game was opened, as System.currentTimeMillis() has it. */
    static long since(File appData) { return file(appData).lastModified(); }

    /** The process with a game to go back to, 0 for none. */
    static int now(File appData) { return over(appData).exists() ? 0 : process(appData); }

    /** The game's process, also while it is ending, 0 when it is gone.
     *  /proc does not tell: Android hides an app's processes from one another there. */
    static int process(File appData) {
        int pid = last(appData);
        if (pid == 0 || pid == android.os.Process.myPid()) return 0;  // numbers are used again, after a restart of the phone from the start
        try {
            Os.kill(pid, 0);  // sends nothing, only asks; other apps' processes answer no
            return pid;
        } catch (ErrnoException gone) {
            return 0;
        }
    }

    /** Android starts a service again that is only gone with its process: also in the next game's. */
    static void stopServices(Context app) {
        for (int i = 0; i < Parts.SERVICES; i++) app.stopService(new Intent().setClassName(app, Parts.SERVICE + i));
    }
}
