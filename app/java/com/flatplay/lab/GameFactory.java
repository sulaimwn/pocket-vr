package com.flatplay.lab;

import android.app.Activity;
import android.app.AppComponentFactory;
import android.app.Application;
import android.content.Intent;
import android.content.pm.ApplicationInfo;

import java.io.File;
import java.io.IOException;

import dalvik.system.PathClassLoader;

/**
 * Opens a game inside this app. In the :game process Android asks this factory
 * for the app's class loader and gets one that holds the game's classes first
 * and ours second, and then for the start screen, where it gets the game's own.
 * All of it is public API (AppComponentFactory, Android 9 and 10).
 *
 * This class comes from Android's first loader, so what it keeps in static
 * fields is not what the classes of the new loader see.
 */
public final class GameFactory extends AppComponentFactory {
    private static Game game;

    @Override
    public ClassLoader instantiateClassLoader(ClassLoader ours, ApplicationInfo app) {
        if (!Application.getProcessName().endsWith(Game.PROCESS)) return ours;
        File data = new File(app.dataDir);
        Report.begin(data);
        Running.begin(data);
        game = Game.selected(data);
        if (game == null) return ours;
        Report.step("opening " + game.label + " (" + game.name + ")");
        StringBuilder classes = new StringBuilder(game.apk().getPath()).append(File.pathSeparator).append(app.sourceDir);
        try {
            classes.insert(0, ScreenMaker.file(game).getPath() + File.pathSeparator);
        } catch (IOException e) {
            Report.failure("no start screen", e);
        }
        if (app.splitSourceDirs != null)
            for (String split : app.splitSourceDirs) classes.append(File.pathSeparator).append(split);
        String libraries = game.libraries().getPath() + File.pathSeparator + app.nativeLibraryDir;
        // Its parent holds Android's classes alone. With our own loader as the
        // parent, our screens would be found where the game's classes are not.
        return new PathClassLoader(classes.toString(), libraries, ClassLoader.getSystemClassLoader().getParent());
    }

    @Override
    public Activity instantiateActivity(ClassLoader loader, String name, Intent intent)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        if (game != null && name.equals("com.flatplay.lab.GameActivity")) {
            String wrong = Screens.cannotOpen(loader, game.screen);
            try {
                if (wrong == null) return super.instantiateActivity(loader, ScreenMaker.name(game.screen), intent);
            } catch (ClassNotFoundException | LinkageError e) {
                wrong = e.toString();
            }
            Report.step("no way to open this game: " + wrong);
        }
        return super.instantiateActivity(loader, name, intent);
    }
}
