package com.flatplay.lab;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

/** Stands where a game's service could not be made. Does nothing, and goes. */
public final class GameService extends Service {
    @Override public IBinder onBind(Intent intent) { return null; }
    @Override public int onStartCommand(Intent intent, int flags, int id) {
        stopSelf();
        return START_NOT_STICKY;
    }
}
