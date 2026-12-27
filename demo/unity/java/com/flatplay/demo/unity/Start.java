package com.flatplay.demo.unity;

import android.app.Application;
import android.content.Context;

import java.util.ArrayList;
import java.util.List;

/** Start-up code of the stand-in's own. Final, as Kotlin makes classes. */
public final class Start extends Application {
    public static final List<String> ORDER = new ArrayList<>();
    static {
        try {
            System.loadLibrary("frida-gadget");  // as a mod's maker writes it into the start of a game (tests/mod)
        } catch (UnsatisfiedLinkError none) {
            // This one is as it was made.
        }
    }

    @Override protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        ORDER.add("attached as " + getPackageName());
    }
    @Override public final void onCreate() {
        super.onCreate();
        ORDER.add("created");
        if (told().equals("quit")) System.exit(1);  // before anybody saw it
    }

    /** What a mod changes in it (tests/mod). */
    public static String word() { return "as its maker wrote it"; }
    public static native int number();  // demo/word.cpp

    /** What the test wants: setprop debug.flatdemo.do restart, or quit, or leave, options, setup and what begins with that (Splash, Levels). */
    public static String told() {
        try (java.util.Scanner in = new java.util.Scanner(Runtime.getRuntime().exec(new String[] {"getprop", "debug.flatdemo.do"}).getInputStream())) {
            return in.hasNextLine() ? in.nextLine().trim() : "";
        } catch (java.io.IOException e) {
            return "";
        }
    }
}
