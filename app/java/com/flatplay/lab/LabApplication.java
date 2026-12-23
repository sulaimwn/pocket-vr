package com.flatplay.lab;

import android.app.Application;
import android.content.ContentProvider;
import android.content.Context;
import android.content.pm.ProviderInfo;

import java.io.File;

/** This app, and in the :game process also the application the opened game sees. */
public final class LabApplication extends Application {
    private Game game;

    @Override
    protected void attachBaseContext(Context base) {
        File data = base.getDataDir();
        if (Application.getProcessName().endsWith(Game.PROCESS)) game = Game.selected(data);
        if (game == null) {
            super.attachBaseContext(base);
            return;
        }
        Report.resume(data);
        Thread.UncaughtExceptionHandler android = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            Report.failure("the game stopped with an error in " + thread.getName(), error);
            if (android != null) android.uncaughtException(thread, error);
        });
        try {
            GameContext.open(base, game);
            super.attachBaseContext(GameContext.application(base));
            Report.step("the game's own details are read");
        } catch (Exception e) {
            Report.failure("the game cannot be read", e);
            game = null;
            super.attachBaseContext(base);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        if (game == null) return;
        if (game.prepared) startProviders("org.venture_emu.game.");
        else PhoneScreen.start(this);
        Report.step("the phone's screen and controls are ready");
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
                provider.attachInfo(this, info);
                Report.step("started: provider " + info.name);
            } catch (ReflectiveOperationException | RuntimeException e) {
                Report.failure("provider " + info.name + " did not start", e);
            }
        }
    }
}
