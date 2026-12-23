package com.flatplay.lab;

import android.app.Application;
import android.content.ComponentCallbacks;
import android.content.Context;

/**
 * The application as the opened game sees it, with the game's own name, pictures
 * and folders. Android itself only ever deals with LabApplication, under this
 * app's real name, so whoever wants to hear from Android is signed up there.
 */
final class GameApplication extends Application {
    private final Application android;

    GameApplication(Application android, GameContext game) {
        this.android = android;
        attachBaseContext(game);
    }

    @Override public Context getApplicationContext() { return this; }

    @Override public void registerActivityLifecycleCallbacks(ActivityLifecycleCallbacks c) {
        android.registerActivityLifecycleCallbacks(c);
    }
    @Override public void unregisterActivityLifecycleCallbacks(ActivityLifecycleCallbacks c) {
        android.unregisterActivityLifecycleCallbacks(c);
    }
    @Override public void registerComponentCallbacks(ComponentCallbacks c) { android.registerComponentCallbacks(c); }
    @Override public void unregisterComponentCallbacks(ComponentCallbacks c) { android.unregisterComponentCallbacks(c); }
    @Override public void registerOnProvideAssistDataListener(OnProvideAssistDataListener l) {
        android.registerOnProvideAssistDataListener(l);
    }
    @Override public void unregisterOnProvideAssistDataListener(OnProvideAssistDataListener l) {
        android.unregisterOnProvideAssistDataListener(l);
    }
}
