package com.flatplay.lab;

import android.app.Activity;
import android.app.Application;
import android.content.ContentProvider;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ProviderInfo;
import android.os.Build;
import android.os.Looper;

import java.io.File;
import java.lang.reflect.Field;
import java.util.Arrays;

/**
 * What the child classes made for a game (ClassMaker) call. It is in the game's
 * loader, beside the game's own classes, in the :game process only.
 */
public final class Shell {
    private Shell() {}

    // --- The application: the first of the game's code to run ---------------------------
    /** Opens the game: from here on it sees itself. */
    public static Context open(Context base) {
        File data = base.getDataDir();
        Report.resume(data);
        Thread.UncaughtExceptionHandler android = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            // A rule for apps of this one's age, which older games' helpers break in the background: without them the game goes on.
            Throwable cause = error;
            while (cause.getCause() != null) cause = cause.getCause();
            if (thread != Looper.getMainLooper().getThread() && cause instanceof IllegalArgumentException
                    && String.valueOf(cause.getMessage()).contains("one of FLAG_IMMUTABLE or FLAG_MUTABLE")) {
                Report.failure("a helper of the game's gave up in " + thread.getName(), error);
                return;
            }
            Report.failure("the game stopped with an error in " + thread.getName(), error);
            if (android != null) android.uncaughtException(thread, error);
        });
        try {
            Context seen = GameContext.open(base, Game.selected(data));
            standIn();
            Report.step("the game's own details are read");
            return seen;
        } catch (Exception e) {
            Report.failure("the game cannot be read", e);
            return base;
        }
    }

    // The headset this app stands in for: a Quest 2, which the older and the newer games know
    // (as runtime.cpp and vrapi.cpp say). Unity's Oculus plugin and others ask who made the
    // device and close the game anywhere else, and engines choose their quality by its name.
    // Only this process sees it.
    private static void standIn() {
        String[][] all = {{"MANUFACTURER", "Oculus"}, {"BRAND", "oculus"}, {"MODEL", "Quest 2"}, {"DEVICE", "hollywood"}, {"PRODUCT", "hollywood"}};
        for (String[] one : all) {
            try {
                Field field = Build.class.getField(one[0]);
                field.setAccessible(true);
                field.set(null, one[1]);
            } catch (ReflectiveOperationException | RuntimeException e) {
                Report.failure("the game will see the phone's own " + one[0], e);
            }
        }
    }

    /** For the translator of 32-bit games. */
    public static String[] environment() {
        GameContext game = GameContext.current();
        return new String[] {game.getPackageName(), game.getPackageCodePath(), game.getApplicationInfo().nativeLibraryDir,
                game.getDataDir().getPath(), game.getCacheDir().getPath()};
    }

    public static void before(Application application) {
        if (GameContext.game() == null) return;
        if (!GameContext.game().prepared) PhoneScreen.start(application);
        startProviders(application);
        Report.step("the phone's screen and controls are ready");
    }

    // Android starts the providers of installed apps, before their application. Many
    // libraries have their start-up code in one.
    private static void startProviders(Application application) {
        ProviderInfo[] all = GameContext.about().providers;
        if (all == null) return;
        ProviderInfo[] sorted = all.clone();
        Arrays.sort(sorted, (a, b) -> Integer.compare(b.initOrder, a.initOrder));
        for (ProviderInfo info : sorted) {
            if (!info.enabled) continue;
            try {
                ContentProvider provider = (ContentProvider) Class.forName(info.name, true, Shell.class.getClassLoader()).getDeclaredConstructor().newInstance();
                provider.attachInfo(application, info);
                Report.step("started: provider " + info.name);
            } catch (ReflectiveOperationException | RuntimeException | LinkageError e) {
                Report.failure("provider " + info.name + " did not start", e);
            }
        }
    }

    // --- Screens and services -----------------------------------------------------------
    public static Context wrap(Context base) { return GameContext.wrap(base); }

    public static void before(Activity screen) {
        String type = ClassMaker.parent(name(screen));
        ActivityInfo info = GameContext.screen(type);
        int theme = info != null && info.theme != 0 ? info.theme : GameContext.about().applicationInfo.theme;
        if (theme != 0) screen.setTheme(theme);
        screen.setIntent(received(screen.getIntent()));
        Report.step((type.equals(GameContext.game().screen) ? "the game's start screen" : "screen " + type) + " is being made");
    }

    public static void after(Activity screen) {
        String type = ClassMaker.parent(name(screen));
        Report.step((type.equals(GameContext.game().screen) ? "the game's start screen" : "screen " + type) + " is up");
    }

    // A child of one of Android's own classes has a name of ours.
    private static String name(Activity screen) {
        Class<?> type = screen.getClass();
        return type.getName().startsWith("com.flatplay.lab.made.") ? type.getSuperclass().getName() : type.getName();
    }

    /** A game's call for another screen, to the place this app keeps for it. */
    public static Intent sent(Intent intent) { return GameContext.toScreen(intent); }

    /** The same on its arrival, as the game sent it. */
    public static Intent received(Intent intent) { return GameContext.received(intent); }

    /** Games made for a headset ask for any way up; on a phone they are played on its side. */
    public static int turned(int way) {
        switch (way) {
            case ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE:
            case ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE:
            case ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE: return way;
            default: return ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        }
    }
}
