package com.flatplay.demo.unity;

import android.app.Application;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.Build;
import android.os.IBinder;
import android.os.Process;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** Work before the game, which its maker gave a process of its own and a kind that Android wants to hear of. It ends that process at its end. */
public class Setup extends Service {
    /** What it leaves for the game: the name of its process. */
    static File left(Context game) { return new File(game.getFilesDir(), "setup"); }
    /** Whether it is over, and was not in the game's own process. */
    public static boolean done(Context game) {
        try {
            String process = new String(Files.readAllBytes(left(game).toPath()), StandardCharsets.UTF_8);
            return !process.isEmpty() && !process.equals(Application.getProcessName());
        } catch (IOException notYet) {
            return false;
        }
    }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel("setup", "setup", NotificationManager.IMPORTANCE_LOW));
        Notification told = new Notification.Builder(this, "setup").setSmallIcon(android.R.drawable.stat_sys_download).setContentTitle("setting up").build();
        startForeground(3, told);  // as older games do, for which Android asks about every kind in the manifest
        if (Build.VERSION.SDK_INT >= 34) startForeground(3, told, 1 << 30);  // FOREGROUND_SERVICE_TYPE_SPECIAL_USE
        try (FileOutputStream out = new FileOutputStream(left(this))) {
            out.write(Application.getProcessName().getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            android.util.Log.e("FlatDemo", "failed: the set-up leaves no word", e);
        }
        stopSelf();
        Process.killProcess(Process.myPid());
        return START_NOT_STICKY;
    }
    @Override public IBinder onBind(Intent intent) { return null; }
}
