package com.flatplay.lab;

import android.annotation.TargetApi;
import android.app.Application;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.database.DatabaseErrorHandler;
import android.database.sqlite.SQLiteDatabase;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.view.Display;
import android.view.LayoutInflater;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;

/**
 * What a game learns about itself: its own name, APK, libraries, pictures and
 * texts, and folders of its own for what it saves. Everything else is
 * Android's answer to this app, which is what the game runs as. It makes no
 * claims about other apps and answers no signature or ownership question.
 */
final class GameContext extends ContextWrapper {
    private static Game game;
    private static PackageInfo about;
    private static Resources resources;
    private static PackageManager packages;
    private static GameContext current;
    private static GameApplication application;

    private GameContext(Context base) { super(base); }

    /** Reads the game once, from the base of this process's application. */
    static void open(Context base, Game opened) throws PackageManager.NameNotFoundException {
        PackageManager real = base.getPackageManager();
        PackageInfo info = real.getPackageArchiveInfo(opened.apk().getPath(), PackageManager.GET_ACTIVITIES
                | PackageManager.GET_META_DATA | PackageManager.GET_PROVIDERS | PackageManager.GET_PERMISSIONS);
        if (info == null || info.applicationInfo == null)
            throw new PackageManager.NameNotFoundException("the game's manifest cannot be read");
        ApplicationInfo app = info.applicationInfo;
        app.sourceDir = app.publicSourceDir = opened.apk().getPath();
        app.nativeLibraryDir = opened.libraries().getPath();
        app.dataDir = opened.data().getPath();
        app.uid = base.getApplicationInfo().uid;
        app.processName = info.packageName;
        app.enabled = true;
        if (info.activities != null) for (ActivityInfo a : info.activities) a.applicationInfo = app;
        // Unity's own switch: without the microphone it says there is none, instead
        // of stopping the game to ask again each time one is looked for.
        if (base.checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            if (app.metaData == null) app.metaData = new Bundle();
            app.metaData.putBoolean("unityplayer.SkipPermissionsDialog", true);
        }
        resources = real.getResourcesForApplication(app);
        game = opened;
        about = info;
        packages = new GamePackages(real, info, base.getPackageName());
    }

    static Context wrap(Context base) { return game == null || base instanceof GameContext ? base : new GameContext(base); }

    /** The application the game sees, beside the one Android knows. */
    static GameApplication application(Application android, Context base) {
        current = new GameContext(base);
        return application = new GameApplication(android, current);
    }

    static GameContext current() { return current; }

    static PackageInfo about() { return about; }

    static Game game() { return game; }

    int theme() {
        ActivityInfo screen = screenInfo();
        return screen != null && screen.theme != 0 ? screen.theme : about.applicationInfo.theme;
    }

    static ActivityInfo screenInfo() {
        if (about.activities != null)
            for (ActivityInfo a : about.activities) if (a.name.equals(game.screen)) return a;
        return null;
    }

    // --- Who asks ----------------------------------------------------------------------
    // Android's own classes also ask a game's context for these two, to pass them on to
    // Android, which knows this app only by its real name.
    private static String asker() {
        for (StackTraceElement f : new Throwable().getStackTrace()) {
            String type = f.getClassName();
            if (!type.startsWith("com.flatplay.lab.Game") && !type.startsWith("com.flatplay.lab.Screens")
                    && !type.equals("android.content.ContextWrapper")) return type;
        }
        return "";
    }

    // --- The game itself -------------------------------------------------------------
    @Override public String getPackageName() {
        String asker = asker();
        return asker.equals("android.app.PendingIntent") || asker.equals("android.app.NotificationManager")
                ? super.getPackageName() : about.packageName;
    }
    @Override public Context getApplicationContext() {
        return application != null ? application : super.getApplicationContext();
    }
    @Override public ApplicationInfo getApplicationInfo() { return about.applicationInfo; }
    @Override public String getPackageCodePath() { return game.apk().getPath(); }
    @Override public String getPackageResourcePath() { return game.apk().getPath(); }
    @Override public PackageManager getPackageManager() {
        String asker = asker();  // a permission question comes from android.app.Activity; NativeActivity reads the game's details
        return asker.startsWith("android.app.") && !asker.equals("android.app.NativeActivity") ? super.getPackageManager() : packages;
    }
    @Override public Resources getResources() { return resources; }
    @Override public AssetManager getAssets() { return resources.getAssets(); }
    // The look goes with the resources: words and pictures in a layout are found through it.
    private Resources.Theme look;
    @Override public Resources.Theme getTheme() {
        if (look == null) setTheme(about.applicationInfo.theme);
        return look;
    }
    @Override public void setTheme(int id) {
        if (look == null) look = resources.newTheme();
        look.applyStyle(id != 0 ? id : android.R.style.Theme_DeviceDefault, true);
    }
    @Override public ClassLoader getClassLoader() { return GameContext.class.getClassLoader(); }
    // Layouts are read with the resources of the context the reader was made for.
    @Override public Object getSystemService(String name) {
        Object service = super.getSystemService(name);
        return LAYOUT_INFLATER_SERVICE.equals(name) ? ((LayoutInflater) service).cloneInContext(this) : service;
    }

    // Android 14 wants newer apps to say who may send them messages. It lets an older
    // game off when installed; here it goes by this app's age, so the same is said for it.
    private static boolean older() { return Build.VERSION.SDK_INT >= 33 && about.applicationInfo.targetSdkVersion < 34; }
    @Override public Intent registerReceiver(BroadcastReceiver r, IntentFilter f) {
        return r != null && older() ? super.registerReceiver(r, f, RECEIVER_EXPORTED) : super.registerReceiver(r, f);
    }
    @Override public Intent registerReceiver(BroadcastReceiver r, IntentFilter f, String permission, Handler h) {
        return r != null && older() ? super.registerReceiver(r, f, permission, h, RECEIVER_EXPORTED)
                : super.registerReceiver(r, f, permission, h);
    }

    // --- Its folders -----------------------------------------------------------------
    private static File made(File folder) {
        folder.mkdirs();
        return folder;
    }
    private static File inside(String name) { return made(new File(game.data(), name)); }
    private File outside(String kind, String type) {
        File root = getBaseContext().getExternalFilesDir(null);
        if (root == null) return null;  // no shared storage right now
        File folder = new File(new File(root, "games/" + game.name), kind);
        return made(type == null ? folder : new File(folder, type));
    }
    @Override public File getDataDir() { return made(game.data()); }
    @Override public File getFilesDir() { return inside("files"); }
    @Override public File getCacheDir() { return inside("cache"); }
    @Override public File getCodeCacheDir() { return inside("code_cache"); }
    @Override public File getNoBackupFilesDir() { return inside("no_backup"); }
    @Override public File getDir(String name, int mode) { return inside("app_" + name); }
    @Override public File getFileStreamPath(String name) { return new File(getFilesDir(), name); }
    @Override public FileInputStream openFileInput(String name) throws FileNotFoundException {
        return new FileInputStream(getFileStreamPath(name));
    }
    @Override public FileOutputStream openFileOutput(String name, int mode) throws FileNotFoundException {
        return new FileOutputStream(getFileStreamPath(name), (mode & MODE_APPEND) != 0);
    }
    @Override public boolean deleteFile(String name) { return getFileStreamPath(name).delete(); }
    @Override public String[] fileList() {
        String[] names = getFilesDir().list();
        return names == null ? new String[0] : names;
    }
    @Override public File getExternalFilesDir(String type) { return outside("files", type); }
    @Override public File[] getExternalFilesDirs(String type) { return new File[] {getExternalFilesDir(type)}; }
    @Override public File getExternalCacheDir() { return outside("cache", null); }
    @Override public File[] getExternalCacheDirs() { return new File[] {getExternalCacheDir()}; }
    @Override public File getObbDir() { return outside("obb", null); }
    @Override public File[] getObbDirs() { return new File[] {getObbDir()}; }
    @Override public File getDatabasePath(String name) {
        return name.startsWith("/") ? new File(name) : new File(inside("databases"), name);
    }
    @Override public SQLiteDatabase openOrCreateDatabase(String name, int mode, SQLiteDatabase.CursorFactory factory) {
        return SQLiteDatabase.openOrCreateDatabase(getDatabasePath(name), factory);
    }
    @Override public SQLiteDatabase openOrCreateDatabase(String name, int mode, SQLiteDatabase.CursorFactory factory,
            DatabaseErrorHandler handler) {
        return SQLiteDatabase.openOrCreateDatabase(getDatabasePath(name).getPath(), factory, handler);
    }
    @Override public boolean deleteDatabase(String name) { return SQLiteDatabase.deleteDatabase(getDatabasePath(name)); }
    // Android keeps these in this app's own folder, so the game's name goes in front.
    @Override public SharedPreferences getSharedPreferences(String name, int mode) {
        return super.getSharedPreferences(game.name + "+" + name, mode);
    }
    @Override public boolean deleteSharedPreferences(String name) {
        return super.deleteSharedPreferences(game.name + "+" + name);
    }

    // --- Contexts made from this one ---------------------------------------------------
    @Override public Context createPackageContext(String name, int flags) throws PackageManager.NameNotFoundException {
        return name.equals(game.name) ? this : super.createPackageContext(name, flags);
    }
    @Override public Context createConfigurationContext(Configuration c) {
        return new GameContext(super.createConfigurationContext(c));
    }
    @Override public Context createDisplayContext(Display d) { return new GameContext(super.createDisplayContext(d)); }
    @TargetApi(30) @Override public Context createWindowContext(int type, Bundle options) {
        return new GameContext(super.createWindowContext(type, options));
    }
    @TargetApi(30) @Override public Context createAttributionContext(String tag) {
        return new GameContext(super.createAttributionContext(tag));
    }
}
