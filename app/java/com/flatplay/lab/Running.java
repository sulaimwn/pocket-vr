package com.flatplay.lab;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * The process the game runs in, noted down by itself: Android's own list leaves
 * out a game that hangs, and says nothing about one that is still being ended.
 * Uses only java.* for GameFactory.
 */
final class Running {
    private Running() {}

    private static File file(File appData) { return new File(appData, "files/game.pid"); }

    static void begin(File appData) {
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

    /** The game's process now, 0 when it is gone. Numbers are used again, so its name must fit too. */
    static int now(File appData) {
        int pid = last(appData);
        if (pid == 0) return 0;
        try {
            String name = new String(Files.readAllBytes(new File("/proc/" + pid + "/cmdline").toPath()), StandardCharsets.UTF_8);
            return name.replace("\0", "").trim().endsWith(Game.PROCESS) ? pid : 0;
        } catch (IOException e) {
            return 0;
        }
    }
}
