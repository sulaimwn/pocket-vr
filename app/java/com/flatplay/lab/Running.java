package com.flatplay.lab;

import android.app.ActivityManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.system.ErrnoException;
import android.system.Os;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;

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
    private static File again(File appData) { return new File(appData, "files/game.again"); }
    /** The next process is one that the library wants. */
    static void ask(File appData) {
        turns(appData).delete();
        again(appData).delete();
        note(asked(appData));
    }
    private static File turns(File appData) { return new File(appData, "files/game.turns"); }
    /** The game itself has called for one of its screens: some end their process then, and the next one is no repeating. Not for ever, either.
     *  Most do not, so this note may lie there for long. */
    static void askAgain(File appData) {
        File turns = turns(appData);
        if (turns.length() >= 3) return;
        try (java.io.FileOutputStream more = new java.io.FileOutputStream(turns, true)) {
            more.write('+');
        } catch (IOException ignored) {
            // Then it is not counted.
        }
        note(again(appData));
    }
    /** Whether the library asked for the process that begins now. Told once. */
    static boolean isAsked(File appData) { return asked(appData).delete(); }
    static boolean repeats(File appData) {
        return !again(appData).delete() && last(appData) != 0 && System.currentTimeMillis() - since(appData) < 15_000 && !Report.read(appData).contains(IN_FRONT);
    }

    // Now and then Android begins a process by itself and then has nothing for it to do: its screen was given up meanwhile, or it is for a
    // service of the last game's. What that game left is kept until a screen comes, or else nobody could say any more why it ended.
    private static File kept(File file) { return new File(file.getPath() + ".kept"); }
    static void keep(File appData) {
        for (File file : new File[] {file(appData), Report.of(appData)}) if (!file.renameTo(kept(file))) kept(file).delete();
    }
    static void giveBack(File appData) {
        for (File file : new File[] {file(appData), Report.of(appData)}) {
            file.delete();
            kept(file).renameTo(file);
        }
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
        away(appData).delete();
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

    // Since when none of the game's screens is in front: for the game's helpers, which may have a process of their own.
    private static File away(File appData) { return new File(appData, "files/game.away"); }
    static void inFront(File appData, boolean is) {
        away(appData).delete();
        if (!is) note(away(appData));
    }
    /** Android opens no screen for an app that the player left more than ten seconds ago. It takes the library for the game. */
    static boolean isAway(File appData) {
        long since = away(appData).lastModified();
        return since != 0 && System.currentTimeMillis() - since > 10_000;
    }

    /** The game's own tasks, in the list of what is open. */
    static List<ActivityManager.AppTask> tasks(Context app) {
        List<ActivityManager.AppTask> own = new ArrayList<>();
        for (ActivityManager.AppTask task : app.getSystemService(ActivityManager.class).getAppTasks()) try {
            ActivityManager.RecentTaskInfo about = task.getTaskInfo();  // from Android 17 on null for one that ended just now
            ComponentName first = about == null || about.baseIntent == null ? null : about.baseIntent.getComponent();
            if (first != null && first.getClassName().startsWith("com.flatplay.lab.Game")) own.add(task);
        } catch (IllegalArgumentException gone) {
            // Until Android 16 it says so like this.
        }
        return own;
    }
    /** Whether this place is the last one of a game that has not closed itself. */
    static boolean isLast(Context app, String place) {
        for (ActivityManager.AppTask task : tasks(app)) try {
            ActivityManager.RecentTaskInfo about = task.getTaskInfo();
            if (about != null && about.topActivity != null && about.topActivity.getClassName().equals(place)) return true;
        } catch (IllegalArgumentException gone) {
            // It ended just now.
        }
        return false;
    }
    static void closeTasks(Context app) {
        for (ActivityManager.AppTask task : tasks(app)) try {
            task.finishAndRemoveTask();
        } catch (IllegalArgumentException gone) {
            // It ended just now.
        }
    }

    /** Android starts a service again that is only gone with its process: also in the next game's. */
    static void stopServices(Context app) {
        for (int i = 0; i < Parts.SERVICES; i++) app.stopService(new Intent().setClassName(app, Parts.SERVICE + i));
        for (int i = 0; i < Parts.HELPERS; i++) app.stopService(new Intent().setClassName(app, Parts.HELPER + i));
    }
    /** What is left of the game when it is over. */
    static void stopHelper(Context app) {
        int helper = listed(app, Game.HELPER);
        if (helper != 0) android.os.Process.killProcess(helper);
    }

    /** One of this app's processes as Android lists it, 0 for none. */
    static int listed(Context app, String process) {
        List<ActivityManager.RunningAppProcessInfo> running = app.getSystemService(ActivityManager.class).getRunningAppProcesses();
        if (running != null) for (ActivityManager.RunningAppProcessInfo p : running) if (p.processName.endsWith(process)) return p.pid;
        return 0;
    }
}
