package com.flatplay.demo.unity;

import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

import com.unity3d.player.UnityPlayerActivity;

/** A helper as they were made before Android 12, which refuses what it does first to newer apps. The game does not end for it, nor for what
 *  it would do half made. */
public class Careless extends Service {
    public static boolean tried;

    @Override public void onCreate() {
        super.onCreate();
        tried = true;
        PendingIntent.getActivity(this, 0, new Intent(this, UnityPlayerActivity.class), 0);
    }
    @Override public int onStartCommand(Intent intent, int flags, int id) { throw new IllegalStateException("it was never made"); }
    @Override public IBinder onBind(Intent intent) { throw new IllegalStateException("it was never made"); }
    @Override public void onDestroy() { throw new IllegalStateException("it was never made"); }
}
