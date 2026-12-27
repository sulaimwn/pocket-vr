package com.flatplay.demo.unity;

import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

import com.unity3d.player.UnityPlayerActivity;

/** A helper as they were made before Android 12, which refuses what it does first to newer apps. The game does not end for it. */
public class Careless extends Service {
    public static boolean tried;

    @Override public void onCreate() {
        super.onCreate();
        tried = true;
        PendingIntent.getActivity(this, 0, new Intent(this, UnityPlayerActivity.class), 0);
    }
    @Override public IBinder onBind(Intent intent) { throw new IllegalStateException("it was never made"); }
}
