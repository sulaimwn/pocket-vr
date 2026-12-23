package com.flatplay.lab;

import android.app.Activity;
import android.content.Context;
import android.content.pm.ActivityInfo;

import java.lang.reflect.Method;
import java.lang.reflect.Modifier;

/** What the start screen made for a game (ScreenMaker) calls. In the game's loader, beside the game's classes. */
public final class Screens {
    private Screens() {}

    public static Context wrap(Context base) { return GameContext.wrap(base); }

    public static void before(Activity screen) {
        GameContext game = GameContext.current();
        int theme = game == null ? 0 : game.theme();
        if (theme != 0) screen.setTheme(theme);
        Report.step("the game's start screen is being made");
    }

    public static void after(Activity screen) { Report.step("the game's start screen is up"); }

    /** Games made for a headset ask for any way up; on a phone they are played on its side. */
    public static int turned(int way) {
        switch (way) {
            case ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE:
            case ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE:
            case ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE: return way;
            default: return ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        }
    }

    /** Why a game's start screen cannot have a child; null when it can. */
    static String cannotOpen(ClassLoader loader, String name) {
        Class<?> type;
        try {
            type = Class.forName(name, false, loader);
        } catch (ClassNotFoundException | LinkageError e) {
            return name + " is not in the game (" + e + ")";
        }
        if (!Activity.class.isAssignableFrom(type)) return name + " is not a screen";
        if (Modifier.isFinal(type.getModifiers())) return name + " is final";
        try {
            if (Modifier.isPrivate(type.getDeclaredConstructor().getModifiers())) return name + " cannot be made";
        } catch (NoSuchMethodException e) {
            return name + " cannot be made without more details";
        }
        for (Class<?> c = type; c != null && c != Activity.class; c = c.getSuperclass())
            for (Method m : c.getDeclaredMethods())
                if (Modifier.isFinal(m.getModifiers()) && (m.getName().equals("onCreate") && m.getParameterCount() == 1
                        || m.getName().equals("attachBaseContext") || m.getName().equals("setRequestedOrientation"))) return c.getName() + "." + m.getName() + " is final";
        return null;
    }
}
