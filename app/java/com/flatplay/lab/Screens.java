package com.flatplay.lab;

import android.app.Activity;
import android.app.NativeActivity;
import android.content.Context;
import android.os.Bundle;

/**
 * The start screens games have, each made into one that sees its own game
 * (GameContext). Their parents come from the game's APK; the build only has
 * their outlines (stubs/).
 */
final class Screens {
    private Screens() {}

    /** Our version of a game's start screen, by name: the classes themselves only load in the game's loader. */
    static String forScreen(ClassLoader loader, String name) {
        try {
            Class<?> type = loader.loadClass(name);
            if (is(loader, "com.unity3d.player.UnityPlayerActivity", type)) return "com.flatplay.lab.Screens$Unity";
            if (is(loader, "com.drbeef.quakequest.GLES3JNIActivity", type)) return "com.flatplay.lab.Screens$Quake";
            if (NativeActivity.class.isAssignableFrom(type)) return "com.flatplay.lab.Screens$Native";
        } catch (ClassNotFoundException missing) {
            Report.step("start screen " + name + " is not in the game");
        }
        return null;
    }

    private static boolean is(ClassLoader loader, String parent, Class<?> type) {
        try {
            return loader.loadClass(parent).isAssignableFrom(type);
        } catch (ClassNotFoundException e) {
            return false;
        }
    }

    public static final class Unity extends com.unity3d.player.UnityPlayerActivity {
        @Override protected void attachBaseContext(Context base) { super.attachBaseContext(GameContext.wrap(base)); }
        @Override protected void onCreate(Bundle state) { before(this); super.onCreate(state); after(this); }
    }

    public static final class Quake extends com.drbeef.quakequest.GLES3JNIActivity {
        @Override protected void attachBaseContext(Context base) { super.attachBaseContext(GameContext.wrap(base)); }
        @Override protected void onCreate(Bundle state) { before(this); super.onCreate(state); after(this); }
    }

    public static final class Native extends NativeActivity {
        @Override protected void attachBaseContext(Context base) { super.attachBaseContext(GameContext.wrap(base)); }
        @Override protected void onCreate(Bundle state) { before(this); super.onCreate(state); after(this); }
    }

    private static void before(Activity screen) {
        GameContext game = GameContext.current();
        int theme = game == null ? 0 : game.theme();
        if (theme != 0) screen.setTheme(theme);
        Report.step("the game's start screen is being made");
    }

    private static void after(Activity screen) {
        Report.step("the game's start screen is up");
    }
}
