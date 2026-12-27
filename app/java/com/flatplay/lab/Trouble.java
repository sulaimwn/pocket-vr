package com.flatplay.lab;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.os.Build;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** Whether the last game ended badly, in words for the player, until they have seen it. */
final class Trouble {
    private Trouble() {}

    private static final java.util.List<Integer> CRASHES = java.util.Arrays.asList(4, 5, 6, 7, 8, 11, 31);  // the signals of an error in native code
    private static final long SOON = 120_000;  // milliseconds: later than that it was more likely the player

    private static File seen(Context context) { return new File(context.getDataDir(), "files/seen.pid"); }

    static void dismiss(Context context) {
        try {
            Files.write(seen(context).toPath(), Integer.toString(Running.last(context.getDataDir())).getBytes(StandardCharsets.UTF_8));
        } catch (IOException ignored) {
            // It is told once more.
        }
    }

    /** Whether this was the last game, and closed before it showed anything. */
    static boolean early(Context context, Game game) {
        String report = Report.read(context.getDataDir());
        return report.contains("(" + game.name + ")") && !report.contains("picture is on the screen");
    }

    // The one that the report is about: another may have been chosen since, and not begun.
    private static Game played(File data, String report) {
        if (report.isEmpty()) return Game.selected(data);
        for (Game game : Game.every(data)) if (report.contains("(" + game.name + ")")) return game;
        return null;
    }

    // A copy that also asks Meta's shop is mostly one that was changed to get a yes. That is no mod to be helped along.
    private static String ofFrida(Game game) {
        if (game.has("libovrplatformloader.so"))
            return " Somebody changed this copy of it: it carries a tool called Frida, which often breaks on newer Androids. The game as its maker published it may work.";
        String version = game.frida();
        // The makers know of it: frida-java-bridge, 422 on GitHub.
        String newest = Build.VERSION.SDK_INT < 37 ? "." : ", but not with version 7.1.0 of its part for Java (frida-java-bridge), which crashes on Android 17: 7.0.13 does not.";
        return " It has a mod in it that is made with Frida" + (version.isEmpty() ? "" : " " + version) + ". One that is older than the phone's Android often crashes there. The mod may work when it is made again with the newest Frida" + newest;
    }

    /** Null when there is nothing to tell. */
    static String of(Context context) {
        File data = context.getDataDir();
        int pid = Running.last(data);
        String report = Report.read(data);
        Game game = played(data, report);
        if (pid == 0 || game == null || Running.process(data) != 0) return null;
        try {
            if (new String(Files.readAllBytes(seen(context).toPath()), StandardCharsets.UTF_8).equals(Integer.toString(pid))) return null;
        } catch (IOException never) {
            // Nothing was dismissed yet.
        }
        if (report.contains("no way to open this game")) return game.label + " starts in a way Pocket VR can't open yet.";
        ApplicationExitInfo end = Build.VERSION.SDK_INT >= 30 ? FullReport.end(context) : null;
        int why = end == null ? 0 : end.getReason();
        if (end != null && FullReport.overLimit(end)) return "Android closed " + game.label + " because it used more memory than this phone allows one app.";
        // Unity's games end themselves with a signal. So does Android, for the memory, on phones that do not tell the two apart.
        boolean itself = report.contains("the game closed itself") || why == ApplicationExitInfo.REASON_EXIT_SELF
                || end != null && why == ApplicationExitInfo.REASON_SIGNALED && end.getStatus() == 9 && ActivityManager.isLowMemoryKillReportSupported();
        if (itself && report.contains(PhoneRuntime.ASKED_IF_BOUGHT) && !report.contains(PhoneScreen.LEFT) && (end == null || end.getTimestamp() - Running.since(data) < SOON))
            return game.label + " asks Meta whether you bought it, and closes when it gets no answer. There is no Meta on a phone, and Pocket VR doesn't answer in its place.";
        // Its own code may end the process without a word to Android.
        if (!game.isFlat() && !report.contains(PhoneScreen.LEFT) && (report.contains("closed itself before") || itself && !report.contains("picture is on the screen")))
            return game.isChinasUnity() ? game.label + " closed itself at once. It is made with the edition of Unity for China, whose games don't let another app open them. Pocket VR leaves that as it is."
                    : game.label + " closed itself before it showed a picture. Some games need files of their own on the phone first, such as the levels of the game they are made for.";
        if (report.contains("the game stopped with an error") || why == ApplicationExitInfo.REASON_CRASH
                || why == ApplicationExitInfo.REASON_CRASH_NATIVE || why == ApplicationExitInfo.REASON_SIGNALED && CRASHES.contains(end.getStatus()))
            return game.label + " crashed." + (game.carriesFrida() ? ofFrida(game) : "");
        if (why == ApplicationExitInfo.REASON_ANR)
            return game.label + " stopped answering, so Android closed it." + (game.waitsForComputer() ? " The Frida in it waits for a program on a computer before the game may begin." : "");
        if (why == ApplicationExitInfo.REASON_LOW_MEMORY) return "Android closed " + game.label + " because it needed the memory.";
        return null;
    }
}
