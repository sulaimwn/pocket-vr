package com.flatplay.demo.unity;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.os.Build;
import android.os.IBinder;

/** Work before the game, which its maker gave a process of its own and a kind that Android wants to hear of. */
public class Setup extends Service {
    public static boolean done;

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel("setup", "setup", NotificationManager.IMPORTANCE_LOW));
        Notification told = new Notification.Builder(this, "setup").setSmallIcon(android.R.drawable.stat_sys_download).setContentTitle("setting up").build();
        if (Build.VERSION.SDK_INT >= 34) startForeground(3, told, 1 << 30);  // FOREGROUND_SERVICE_TYPE_SPECIAL_USE
        else startForeground(3, told);
        done = true;
        stopSelf();
        return START_NOT_STICKY;
    }
    @Override public IBinder onBind(Intent intent) { return null; }
}
