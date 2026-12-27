package com.flatplay.demo.unity;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;

/** Work beside the game: started once, spoken to, and stopped by itself. */
public class Helper extends Service {
    public static boolean stopped;

    public final class Line extends Binder { public String word() { return getString(R.string.word) + ", " + started + ", " + (getApplication() instanceof Start); } }
    private int started;

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        started += intent.getIntExtra("n", 0);
        return START_NOT_STICKY;
    }
    @Override public final IBinder onBind(Intent intent) { return new Line(); }  // as Firebase's are
    @Override public boolean onUnbind(Intent intent) {
        stopSelf();
        return false;
    }
    @Override public void onDestroy() { stopped = true; }
}
