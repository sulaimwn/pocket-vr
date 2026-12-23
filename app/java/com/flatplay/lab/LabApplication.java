package com.flatplay.lab;

import android.app.Application;
import android.content.ContentProvider;
import android.content.Context;
import android.content.pm.ProviderInfo;
import android.os.Build;

import java.io.File;
import java.lang.reflect.Field;

/**
 * This app, as Android knows it: always under its own name, also in the :game
 * process. The opened game sees a GameApplication instead.
 */
public final class LabApplication extends Application {
    private Game game;
    private GameApplication seen;

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        File data = base.getDataDir();
        if (Application.getProcessName().endsWith(Game.PROCESS)) game = Game.selected(data);
        if (game == null) return;
        Report.resume(data);
        Thread.UncaughtExceptionHandler android = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            Report.failure("the game stopped with an error in " + thread.getName(), error);
            if (android != null) android.uncaughtException(thread, error);
        });
        try {
            GameContext.open(base, game);
            seen = GameContext.application(this, base);
            Report.step("the game's own details are read");
        } catch (Exception e) {
            Report.failure("the game cannot be read", e);
            game = null;
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        if (game == null) return;
        standIn();
        String own = GameContext.about().applicationInfo.className;
        if (own != null) Report.step("not started: the game's own application " + own);
        if (game.prepared) startProviders("org.venture_emu.game.");
        else PhoneScreen.start(seen);
        Report.step("the phone's screen and controls are ready");
    }

    // The headset this app stands in for. Unity's Oculus plugin and others ask who made
    // the device and close the game anywhere else. Only this process sees it.
    private static void standIn() {
        try {
            Field maker = Build.class.getField("MANUFACTURER");
            maker.setAccessible(true);
            maker.set(null, "Oculus");
        } catch (ReflectiveOperationException | RuntimeException e) {
            Report.failure("the game will see the phone's maker", e);
        }
    }

    // Android starts the providers of installed apps only. A copy prepared by the
    // older app has its start-up code in one.
    private void startProviders(String prefix) {
        ProviderInfo[] all = GameContext.about().providers;
        if (all == null) return;
        for (ProviderInfo info : all) {
            if (!info.name.startsWith(prefix)) {
                Report.step("left out: provider " + info.name);
                continue;
            }
            try {
                info.applicationInfo = GameContext.about().applicationInfo;
                ContentProvider provider = (ContentProvider) getClassLoader().loadClass(info.name).getDeclaredConstructor().newInstance();
                provider.attachInfo(seen, info);
                Report.step("started: provider " + info.name);
            } catch (ReflectiveOperationException | RuntimeException e) {
                Report.failure("provider " + info.name + " did not start", e);
            }
        }
    }
}
