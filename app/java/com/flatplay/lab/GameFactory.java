package com.flatplay.lab;

import android.app.Activity;
import android.app.AppComponentFactory;
import android.app.Application;
import android.app.Service;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.opengl.EGL14;
import android.opengl.EGLDisplay;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;

import java.io.File;
import java.io.IOException;

import dalvik.system.PathClassLoader;

/**
 * Opens a game inside this app. In the :game process Android asks this factory
 * for the app's class loader and gets one that holds the game's classes first and
 * ours second. Then it asks for the application, for screens and for services, by
 * the names in this app's manifest, and gets the game's own (Parts, ClassMaker).
 * All of it is public API (AppComponentFactory, Android 9 and 10).
 *
 * This class comes from Android's first loader, so what it keeps in static
 * fields is not what the classes of the new loader see.
 */
public final class GameFactory extends AppComponentFactory {
    private static Game game;
    private static File data;
    static boolean repeated;  // Android wants to open a game again that has just ended by itself (GameActivity)

    @Override
    public ClassLoader instantiateClassLoader(ClassLoader ours, ApplicationInfo app) {
        String process = Application.getProcessName();
        boolean helper = process.endsWith(Game.HELPER);  // of the game that runs already
        if (!helper && !process.endsWith(Game.PROCESS)) return ours;
        data = new File(app.dataDir);
        if (helper) Report.resume(data);
        else {
            unasked = !Running.isAsked(data);
            repeated = unasked && Running.repeats(data);
            if (repeated) return ours;  // the report stays as the first one left it
            if (unasked) Running.keep(data);
            Report.begin(data);
            Running.begin(data);
        }
        game = Game.selected(data);
        if (game == null) return ours;
        Report.step((helper ? "a process for helpers of " : "opening ") + game.label + " (" + game.name + ")");
        StringBuilder classes = new StringBuilder();
        if (!helper) Names.link(game, app.nativeLibraryDir);
        try {
            Children.prepare(game);  // done already when it was opened from the library
            for (File file : Children.files(game)) classes.append(file.getPath()).append(File.pathSeparator);
        } catch (IOException | RuntimeException e) {
            Report.failure("the game's parts cannot be prepared", e);
        }
        for (File apk : game.apks()) classes.append(apk.getPath()).append(File.pathSeparator);
        classes.append(app.sourceDir);
        if (app.splitSourceDirs != null)
            for (String split : app.splitSourceDirs) classes.append(File.pathSeparator).append(split);
        // Libraries that Android has only for apps that name them, as this one's manifest does.
        if (app.sharedLibraryFiles != null)
            for (String shared : app.sharedLibraryFiles) if (shared.endsWith(".jar") || shared.endsWith(".apk")) classes.append(File.pathSeparator).append(shared);
        String libraries = game.libraries().getPath() + File.pathSeparator + app.nativeLibraryDir;
        // Its parent holds Android's classes alone. With our own loader as the
        // parent, our classes would be found where the game's are not.
        return new PathClassLoader(classes.toString(), libraries, ClassLoader.getSystemClassLoader().getParent());
    }

    @Override
    public Application instantiateApplication(ClassLoader loader, String name)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        Application app = game == null ? super.instantiateApplication(loader, name) : games(loader);
        if (unasked && game != null) expectScreen(app);
        return app;
    }
    private Application games(ClassLoader loader) throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        if (game.carriesFrida()) try {
            Class.forName(Shell.class.getName(), true, loader).getMethod("first", File.class).invoke(null, data);
        } catch (ReflectiveOperationException | LinkageError e) {
            Report.failure("the game's mod begins before its files are found", e);
        }
        String wrong = Children.wrong(game, game.application);
        if (wrong == null) {
            try {
                return super.instantiateApplication(loader, ClassMaker.child(game.application));
            } catch (ReflectiveOperationException | LinkageError e) {
                wrong = e.toString();
            }
        }
        Report.step("the game's own application " + game.application + " is left out: " + wrong);
        return super.instantiateApplication(loader, ClassMaker.child(Game.PLAIN));
    }

    @Override
    public Activity instantiateActivity(ClassLoader loader, String name, Intent intent)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        String type = game == null ? null : Parts.screenAt(game, name);
        screens = true;
        if (type != null) {
            String wrong = Children.wrong(game, type);
            settleGraphics();
            try {
                if (wrong == null) return super.instantiateActivity(loader, ClassMaker.child(type), intent);
            } catch (ClassNotFoundException | LinkageError e) {
                wrong = e.toString();
            }
            Report.step((name.equals(Parts.START) ? "no way to open this game: " : "no way to open screen ") + type + ": " + wrong);
        }
        // GameActivity's own class says so on the screen.
        return super.instantiateActivity(loader, name.startsWith(Parts.SCREEN) ? Parts.START : name, intent);
    }

    // Android began this process by itself. When it has a screen for it, that is next in line once the game's application is made.
    private static boolean unasked, screens;
    private static void expectScreen(Application app) {
        Handler main = new Handler(Looper.getMainLooper());
        main.post(() -> main.postDelayed(() -> {
            if (screens) return;
            Report.step("no screen came: this process ends, and what the last one left is put back");
            Context own = app;  // the game's, around ours
            while (own instanceof ContextWrapper && ((ContextWrapper) own).getBaseContext() != null) own = ((ContextWrapper) own).getBaseContext();
            Running.stopServices(own);  // or Android begins it once more for one of them
            Running.giveBack(data);
            Process.killProcess(Process.myPid());
        }, 3000));
    }

    // Android loads the graphics driver on a thread of its own just before this, and that takes the linker's lock now and then. The game's class
    // may load a library whose first code asks for the same driver, with that lock in its hands: each waited for the other for ever. So it is
    // waited for here, where nothing is held.
    private static boolean settled;
    private static void settleGraphics() {
        if (settled) return;
        settled = true;
        EGLDisplay display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
        int[] version = new int[2];
        if (display != EGL14.EGL_NO_DISPLAY) EGL14.eglInitialize(display, version, 0, version, 1);
    }

    @Override
    public Service instantiateService(ClassLoader loader, String name, Intent intent)
            throws InstantiationException, IllegalAccessException, ClassNotFoundException {
        String type = game == null ? null : Parts.serviceAt(game, name);
        if (type != null) {
            Report.step("service " + type + " is being made");
            try {
                return super.instantiateService(loader, ClassMaker.child(type), intent);
            } catch (ClassNotFoundException | LinkageError e) {
                Report.step("no way to start service " + type + ": " + e);
            }
        }
        return super.instantiateService(loader, name.startsWith(Parts.SERVICE) || name.startsWith(Parts.HELPER) ? Parts.SERVICE : name, intent);
    }
}
