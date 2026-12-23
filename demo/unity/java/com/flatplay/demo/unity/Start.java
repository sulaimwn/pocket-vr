package com.flatplay.demo.unity;

import android.app.Application;
import android.content.Context;

import java.util.ArrayList;
import java.util.List;

/** Start-up code of the stand-in's own. Final, as Kotlin makes classes. */
public final class Start extends Application {
    public static final List<String> ORDER = new ArrayList<>();

    @Override protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        ORDER.add("attached as " + getPackageName());
    }
    @Override public final void onCreate() {
        super.onCreate();
        ORDER.add("created");
    }
}
