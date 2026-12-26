package com.flatplay.lab;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Build;
import android.util.Base64;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.zip.GZIPOutputStream;

/**
 * Everything that explains how the last game went, in one text file: this app's
 * steps, how Android says the game ended, and the messages of this app and the
 * game. Android gives an app no other app's messages. Sent only by the player.
 */
final class FullReport {
    private FullReport() {}

    static File write(Context context) throws IOException {
        File file = ReportProvider.file(context);
        try (OutputStream out = new FileOutputStream(file)) {
            line(out, about(context));
            line(out, Report.read(context.getDataDir()));
            ApplicationExitInfo end = Build.VERSION.SDK_INT >= 30 ? end(context) : null;
            if (end != null) {
                line(out, "ended: " + words(end));
                trace(out, end);
            }
            line(out, "\n--- messages");
            Process log = new ProcessBuilder("logcat", "-d", "-v", "threadtime", "-b", "main,crash").redirectErrorStream(true).start();
            try (InputStream in = log.getInputStream()) {
                Importer.copy(in, out, null);
            }
        }
        return file;
    }

    private static void line(OutputStream out, String text) throws IOException {
        out.write((text + "\n").getBytes(StandardCharsets.UTF_8));
    }

    static String about(Context context) {
        return version(context) + " on " + Build.MANUFACTURER + " " + Build.MODEL + ", Android " + Build.VERSION.RELEASE;
    }

    static String version(Context context) {
        String version = "?";
        try {
            PackageInfo own = context.getPackageManager().getPackageInfo(context.getPackageName(), 0);
            version = own.versionName;
        } catch (PackageManager.NameNotFoundException ignored) {
            // It is this app.
        }
        return "Pocket VR " + version;
    }

    /** What Android noted about the end of the last game's process; null while it runs. */
    @android.annotation.TargetApi(30)
    static ApplicationExitInfo end(Context context) {
        int pid = Running.last(context.getDataDir());
        if (pid == 0 || Running.process(context.getDataDir()) != 0) return null;
        for (ApplicationExitInfo end : context.getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, pid, 1))
            if (end.getProcessName().endsWith(Game.PROCESS)) return end;
        return null;
    }

    /** Android 17 has a limit for each app. Its first versions give no reason of its own (it is 17 from API 37.2 on), and say it in words. */
    @android.annotation.TargetApi(30)
    static boolean overLimit(ApplicationExitInfo end) { return end.getReason() == 17 || String.valueOf(end.getDescription()).contains("MemoryLimiter"); }

    @android.annotation.TargetApi(30)
    static String words(ApplicationExitInfo end) {
        String why;
        if (overLimit(end)) why = "it used more memory than Android allows one app";
        else switch (end.getReason()) {
            case ApplicationExitInfo.REASON_CRASH: why = "the game crashed (Java)"; break;
            case ApplicationExitInfo.REASON_CRASH_NATIVE: why = "the game crashed (native code, signal " + end.getStatus() + ")"; break;
            case ApplicationExitInfo.REASON_ANR: why = "the game stopped answering"; break;
            case ApplicationExitInfo.REASON_LOW_MEMORY: why = "Android needed its memory"; break;
            case ApplicationExitInfo.REASON_EXIT_SELF: why = "the game closed itself (" + end.getStatus() + ")"; break;
            case ApplicationExitInfo.REASON_SIGNALED: why = end.getStatus() == 9 ? "it was closed" : "signal " + end.getStatus(); break;
            case ApplicationExitInfo.REASON_USER_REQUESTED: why = "it was closed"; break;
            default: why = "reason " + end.getReason() + ", status " + end.getStatus(); break;
        }
        return why + (end.getDescription() == null || end.getDescription().isEmpty() ? "" : " [" + end.getDescription() + "]");
    }

    // A crash's own notes, from Android 12 on. They are packed data for native crashes.
    @android.annotation.TargetApi(30)
    private static void trace(OutputStream out, ApplicationExitInfo end) throws IOException {
        try (InputStream in = end.getTraceInputStream()) {
            if (in == null) return;
            if (end.getReason() != ApplicationExitInfo.REASON_CRASH_NATIVE) {
                Importer.copy(in, out, null);
                return;
            }
            ByteArrayOutputStream packed = new ByteArrayOutputStream();
            try (GZIPOutputStream zip = new GZIPOutputStream(packed)) {
                Importer.copy(in, zip, null);
            }
            line(out, "--- crash notes (gzip, base64)\n" + Base64.encodeToString(packed.toByteArray(), Base64.DEFAULT) + "---");
        }
    }
}
