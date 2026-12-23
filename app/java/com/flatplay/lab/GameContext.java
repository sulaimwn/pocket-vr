package com.flatplay.lab;

import android.annotation.TargetApi;
import android.app.job.JobScheduler;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.ContentResolver;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.ServiceConnection;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.ComponentInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.database.DatabaseErrorHandler;
import android.database.sqlite.SQLiteDatabase;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.IBinder;
import android.os.Process;
import android.view.Display;
import android.view.LayoutInflater;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.util.Collections;
import java.util.IdentityHashMap;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.Executor;

/**
 * What a game learns about itself: its own name, APK, libraries, pictures and
 * texts, folders of its own for what it saves, and the way to its other screens
 * and its services. Everything else is Android's answer to this app, which is what
 * the game runs as. It makes no claims about other apps or about ownership.
 */
final class GameContext extends ContextWrapper {
    private static Game game;
    private static PackageInfo about;
    private static Resources resources;
    private static PackageManager packages;
    private static GameContext current;
    private static String ours;

    private GameContext(Context base) { super(base); }

    /** Reads the game once, from the base of this process's application, and returns what its application sees. */
    static Context open(Context base, Game opened) throws PackageManager.NameNotFoundException {
        PackageManager real = base.getPackageManager();
        PackageInfo info = real.getPackageArchiveInfo(opened.apk().getPath(), PackageManager.GET_ACTIVITIES | PackageManager.GET_SERVICES
                | PackageManager.GET_RECEIVERS | PackageManager.GET_PROVIDERS | PackageManager.GET_META_DATA | PackageManager.GET_PERMISSIONS
                | PackageManager.GET_CONFIGURATIONS);
        if (info == null || info.applicationInfo == null)
            throw new PackageManager.NameNotFoundException("the game's manifest cannot be read");
        ApplicationInfo app = info.applicationInfo;
        app.sourceDir = app.publicSourceDir = opened.apk().getPath();
        app.nativeLibraryDir = opened.libraries().getPath();
        app.dataDir = opened.data().getPath();
        app.uid = base.getApplicationInfo().uid;
        app.processName = info.packageName;
        app.enabled = true;
        for (ComponentInfo[] all : new ComponentInfo[][] {info.activities, info.services, info.receivers, info.providers})
            if (all != null) for (ComponentInfo c : all) c.applicationInfo = app;
        // Unity's own switch: without the microphone it says there is none, instead
        // of stopping the game to ask again each time one is looked for.
        if (base.checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            if (app.metaData == null) app.metaData = new Bundle();
            app.metaData.putBoolean("unityplayer.SkipPermissionsDialog", true);
        }
        resources = real.getResourcesForApplication(app);
        about = info;
        ours = base.getPackageName();
        packages = new GamePackages(real, info, ours);
        game = opened;
        return current = new GameContext(base);
    }

    static Context wrap(Context base) { return game == null || base instanceof GameContext ? base : new GameContext(base); }

    /** What the game's application sees. */
    static GameContext current() { return current; }

    static PackageInfo about() { return about; }

    static Game game() { return game; }

    /** What the game's manifest says about one of its screens, by the name of its class; null for a stranger. */
    static ActivityInfo screen(String type) {
        if (about.activities != null)
            for (ActivityInfo a : about.activities) if (a.name.equals(type) || type.equals(a.targetActivity)) return a;
        return null;
    }

    // --- The game's calls for its own screens and services -------------------------------
    // Android knows none of them, only the places this app's manifest keeps (Parts).
    private static boolean isGame(ComponentName to) {
        return to != null && (to.getPackageName().equals(about.packageName) || to.getPackageName().equals(ours));
    }

    static Intent toScreen(Intent intent) {
        if (intent == null || game == null) return intent;
        ComponentName to = intent.getComponent();
        // The phone's settings know this app: "all files for me", as some games ask by themselves.
        Uri page = intent.getData();
        if (page != null && "package".equals(page.getScheme()) && about.packageName.equals(page.getSchemeSpecificPart()))
            return new Intent(intent).setData(Uri.fromParts("package", ours, null));
        // "This app, from the start", as games ask when they want to be started again.
        if (to == null && about.packageName.equals(intent.getPackage()) && Intent.ACTION_MAIN.equals(intent.getAction()))
            to = new ComponentName(about.packageName, game.screen);
        if (!isGame(to)) return intent;
        ActivityInfo info = screen(ClassMaker.parent(to.getClassName()));
        if (info == null) return intent;
        String type = info.targetActivity != null ? info.targetActivity : info.name, place = Parts.placeOfScreen(game, type), wrong = Children.wrong(game, type);
        if (place == null || wrong != null) {
            Report.step("screen " + type + " cannot be opened: " + (wrong != null ? wrong : "there are too many"));
            return intent;
        }
        Intent out = new Intent(intent).setPackage(null).setComponent(new ComponentName(ours, place));
        if (info.launchMode == ActivityInfo.LAUNCH_SINGLE_TOP) out.addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
        else if (info.launchMode != ActivityInfo.LAUNCH_MULTIPLE) out.addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        if ((info.flags & ActivityInfo.FLAG_NO_HISTORY) != 0) out.addFlags(Intent.FLAG_ACTIVITY_NO_HISTORY);
        return out;
    }

    private static Intent toService(Intent intent) {
        if (intent == null || !isGame(intent.getComponent())) return intent;
        String type = ClassMaker.parent(intent.getComponent().getClassName()), place = Parts.placeOfService(game, type), wrong = Children.wrong(game, type);
        if (place == null || wrong != null) {
            Report.step("service " + type + " cannot be started" + (wrong != null ? ": " + wrong : ""));
            return intent;
        }
        return new Intent(intent).setPackage(null).setComponent(new ComponentName(ours, place));
    }

    /** An intent that came to one of this app's places, as the game sent it. */
    static Intent received(Intent intent) {
        if (intent == null || game == null || intent.getComponent() == null || !intent.getComponent().getPackageName().equals(ours)) return intent;
        String place = intent.getComponent().getClassName(), type = Parts.screenAt(game, place);
        if (type == null) type = Parts.serviceAt(game, place);
        if (type == null) return intent;
        Intent out = new Intent(intent).setComponent(new ComponentName(about.packageName, type));
        // The library's own call for the game: a launcher's would say this.
        if (place.equals(Parts.START) && out.getAction() == null) out.setAction(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        return out;
    }

    @Override public void startActivity(Intent intent) { super.startActivity(toScreen(intent)); }
    @Override public void startActivity(Intent intent, Bundle options) { super.startActivity(toScreen(intent), options); }
    @Override public void startActivities(Intent[] intents) { startActivities(intents, null); }
    @Override public void startActivities(Intent[] intents, Bundle options) {
        Intent[] all = new Intent[intents.length];
        for (int i = 0; i < all.length; i++) all[i] = toScreen(intents[i]);
        super.startActivities(all, options);
    }
    private static ComponentName started(Intent asked, ComponentName place) { return place == null || !isGame(asked.getComponent()) ? place : asked.getComponent(); }
    @Override public ComponentName startService(Intent service) { return started(service, super.startService(toService(service))); }
    @Override public ComponentName startForegroundService(Intent service) { return started(service, super.startForegroundService(toService(service))); }
    @Override public boolean stopService(Intent service) { return super.stopService(toService(service)); }
    @Override public boolean bindService(Intent service, ServiceConnection to, int flags) { return super.bindService(toService(service), line(to), flags); }
    @Override public boolean bindService(Intent service, int flags, Executor executor, ServiceConnection to) {
        return super.bindService(toService(service), flags, executor, line(to));
    }
    @TargetApi(34) @Override public boolean bindService(Intent service, ServiceConnection to, BindServiceFlags flags) {
        return super.bindService(toService(service), line(to), flags);
    }
    @TargetApi(34) @Override public boolean bindService(Intent service, BindServiceFlags flags, Executor executor, ServiceConnection to) {
        return super.bindService(toService(service), flags, executor, line(to));
    }
    @Override public void unbindService(ServiceConnection from) {
        ServiceConnection line = LINES.remove(from);
        super.unbindService(line != null ? line : from);
    }

    // The game's end of a line to a service, which is told the service's own name.
    private static final Map<ServiceConnection, ServiceConnection> LINES = Collections.synchronizedMap(new IdentityHashMap<>());
    private static ServiceConnection line(ServiceConnection to) {
        return LINES.computeIfAbsent(to, game -> new ServiceConnection() {
            private ComponentName own(ComponentName place) {
                String type = place.getPackageName().equals(ours) ? Parts.serviceAt(GameContext.game, place.getClassName()) : null;
                return type != null ? new ComponentName(about.packageName, type) : place;
            }
            @Override public void onServiceConnected(ComponentName place, IBinder binder) { game.onServiceConnected(own(place), binder); }
            @Override public void onServiceDisconnected(ComponentName place) { game.onServiceDisconnected(own(place)); }
            @Override public void onBindingDied(ComponentName place) { game.onBindingDied(own(place)); }
            @Override public void onNullBinding(ComponentName place) { game.onNullBinding(own(place)); }
        });
    }

    // --- Who asks ----------------------------------------------------------------------
    // The game's context is also asked by Android's own classes, which pass the answer on
    // to Android, and Android knows this app only by its real name.
    private static final ClassLoader ANDROID = ClassLoader.getSystemClassLoader().getParent();
    private static final Map<String, Boolean> ANDROIDS = new ConcurrentHashMap<>();

    private static boolean androidAsks() {
        for (StackTraceElement f : new Throwable().getStackTrace()) {
            String type = f.getClassName();
            // Those that only pass the question on. A name is made by the game for its own parts, and by Android's Service for the place it is in.
            if (type.startsWith("com.flatplay.lab.Game") || type.startsWith("com.flatplay.lab.Shell") || type.equals("android.content.ContextWrapper")
                    || type.equals("android.content.ComponentName")
                    || type.startsWith("java.") || type.startsWith("jdk.") || type.startsWith("sun.") || type.startsWith("dalvik.") || type.startsWith("libcore."))
                continue;
            // The game's native code speaks through the first; the others name the game's own parts and files.
            if (type.equals("android.app.NativeActivity") || type.equals("android.content.Intent") || type.startsWith("android.preference.")
                    || type.equals("android.app.Activity") && f.getMethodName().equals("getLocalClassName")) return false;
            return ANDROIDS.computeIfAbsent(type, name -> {
                try {
                    Class.forName(name, false, ANDROID);
                    return true;
                } catch (ClassNotFoundException | LinkageError theGames) {
                    return false;
                }
            });
        }
        return false;
    }

    // --- The game itself -------------------------------------------------------------
    @Override public String getPackageName() { return androidAsks() ? super.getPackageName() : about.packageName; }
    @Override public ApplicationInfo getApplicationInfo() { return about.applicationInfo; }
    @Override public String getPackageCodePath() { return game.apk().getPath(); }
    @Override public String getPackageResourcePath() { return game.apk().getPath(); }
    @Override public PackageManager getPackageManager() { return androidAsks() ? super.getPackageManager() : packages; }
    @Override public ContentResolver getContentResolver() {
        return game != null && game.asksBroker && Broker.asksFromNative() ? Broker.over(getBaseContext()) : super.getContentResolver();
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
        // Unity listens for phone calls. That takes a permission since Android 12, which its older versions do not expect.
        if ("telephony_registry".equals(name) && Build.VERSION.SDK_INT >= 31
                && super.checkSelfPermission(android.Manifest.permission.READ_PHONE_STATE) != PackageManager.PERMISSION_GRANTED) return null;
        Object service = super.getSystemService(name);
        if (JOB_SCHEDULER_SERVICE.equals(name) && service != null) return new GameJobs((JobScheduler) service, about.packageName);
        return LAYOUT_INFLATER_SERVICE.equals(name) ? ((LayoutInflater) service).cloneInContext(this) : service;
    }

    // Android 14 wants newer apps to say who may send them messages. It lets an older
    // game off when installed; here it goes by this app's age, so the same is said for it.
    @Override public Intent registerReceiver(BroadcastReceiver r, IntentFilter f) {
        return r != null && Build.VERSION.SDK_INT >= 33 ? super.registerReceiver(r, f, RECEIVER_EXPORTED) : super.registerReceiver(r, f);
    }
    @Override public Intent registerReceiver(BroadcastReceiver r, IntentFilter f, String permission, Handler h) {
        // Libraries keep others out with a permission of the game's own, which Android does not know.
        String known = isOwn(permission) ? null : permission;
        return r != null && Build.VERSION.SDK_INT >= 33 ? super.registerReceiver(r, f, known, h, RECEIVER_EXPORTED)
                : super.registerReceiver(r, f, known, h);
    }
    // To the game itself is to this app.
    private static Intent toItself(Intent message) { return about.packageName.equals(message.getPackage()) ? new Intent(message).setPackage(ours) : message; }
    @Override public void sendBroadcast(Intent message) { super.sendBroadcast(toItself(message)); }
    @Override public void sendBroadcast(Intent message, String permission) { super.sendBroadcast(toItself(message), isOwn(permission) ? null : permission); }
    @Override public void sendOrderedBroadcast(Intent message, String permission) { super.sendOrderedBroadcast(toItself(message), isOwn(permission) ? null : permission); }
    @Override public void sendOrderedBroadcast(Intent message, String permission, BroadcastReceiver last, Handler h, int code, String data, Bundle extras) {
        super.sendOrderedBroadcast(toItself(message), isOwn(permission) ? null : permission, last, h, code, data, extras);
    }

    // --- What it may do ----------------------------------------------------------------
    private static boolean isOwn(String permission) { return permission != null && permission.startsWith(about.packageName + "."); }
    /** Android's answer is about this app. It knows nothing of the game's own permissions, and gives files under a newer one than older games ask for. */
    static int allowed(String permission, int answer) {
        boolean files = android.Manifest.permission.READ_EXTERNAL_STORAGE.equals(permission) || android.Manifest.permission.WRITE_EXTERNAL_STORAGE.equals(permission);
        return isOwn(permission) || files && Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager() ? PackageManager.PERMISSION_GRANTED : answer;
    }
    @Override public int checkSelfPermission(String permission) { return allowed(permission, super.checkSelfPermission(permission)); }
    @Override public int checkCallingOrSelfPermission(String permission) { return allowed(permission, super.checkCallingOrSelfPermission(permission)); }
    @Override public int checkPermission(String permission, int pid, int uid) {
        int answer = super.checkPermission(permission, pid, uid);
        return uid == Process.myUid() ? allowed(permission, answer) : answer;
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
