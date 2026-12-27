package com.flatplay.lab;

import android.annotation.TargetApi;
import android.app.Application;
import android.app.PendingIntent;
import android.app.job.JobScheduler;
import android.content.ActivityNotFoundException;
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
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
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
import java.util.Arrays;
import java.util.Collections;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.Executor;
import java.util.regex.Pattern;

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
    private static GamePackages packages;
    private static GameContext current;
    private static String ours, process;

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
        Importer.name(app, opened.apk(), opened.parts());
        info.splitNames = app.splitNames;
        app.nativeLibraryDir = opened.libraries().getPath();
        app.dataDir = opened.data().getPath();
        app.uid = base.getApplicationInfo().uid;
        process = app.processName;
        app.processName = Application.getProcessName();  // libraries compare the two to know whether this is the game's main one
        app.enabled = true;
        for (ComponentInfo[] all : new ComponentInfo[][] {info.activities, info.services, info.receivers, info.providers})
            if (all != null) for (ComponentInfo c : all) c.applicationInfo = app;
        // Unity's own switch: without the microphone it says there is none, instead
        // of stopping the game to ask again each time one is looked for.
        if (app.metaData == null) app.metaData = new Bundle();
        if (base.checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED)
            app.metaData.putBoolean("unityplayer.SkipPermissionsDialog", true);
        // Unreal's: its Java half looks for the data file where only the game itself may look, and opens a download page
        // when there is none. Its other half finds the file here by itself (paths.cpp).
        if (opened.isUnreal() && Extra.has(base, opened)) for (String maker : new String[] {"ue4", "unreal"}) {
            String note = "com.epicgames." + maker + ".GameActivity.bHasOBBFiles";
            if (app.metaData.containsKey(note)) app.metaData.putBoolean(note, false);
        }
        // Its first screen, where a game has one, asks for these and goes no further without a yes to all. Android has none to give for the
        // files of older games, and the game has a folder of its own here. What the player may be asked was asked in the library.
        if (opened.isUnreal()) for (String maker : new String[] {"ue4", "unreal"}) {
            String note = "com.epicgames." + maker + ".GameActivity.StartupPermissions", asks = app.metaData.getString(note);
            if (asks == null) continue;
            StringBuilder given = new StringBuilder();
            for (String one : asks.split(",")) if (!one.trim().isEmpty() && base.checkSelfPermission(one.trim()) == PackageManager.PERMISSION_GRANTED)
                given.append(given.length() == 0 ? "" : ",").append(one.trim());
            app.metaData.putString(note, given.toString());
        }
        // SDL's: one screen of the game may follow another in the same process.
        app.metaData.putString("SDL_ENV.SDL_ANDROID_ALLOW_RECREATE_ACTIVITY", "1");
        // Newer apps read no archive in which a name begins with "/" or has "..", as some older games' own do.
        if (Build.VERSION.SDK_INT >= 34 && app.targetSdkVersion < 34) dalvik.system.ZipPathValidator.clearCallback();
        resources = real.getResourcesForApplication(app);
        about = info;
        ours = base.getPackageName();
        packages = new GamePackages(real, info, ours);
        game = opened;
        if (opened.old && opened.has("libunity.so") && app.targetSdkVersion > Build.VERSION_CODES.N_MR1) {
            older = new ApplicationInfo(app);
            older.targetSdkVersion = Build.VERSION_CODES.N_MR1;
        }
        return current = new GameContext(base);
    }

    static Context wrap(Context base) { return game == null || base instanceof GameContext ? base : new GameContext(base); }

    /** What the game's application sees. */
    static GameContext current() { return current; }

    static PackageInfo about() { return about; }

    /** The process that this screen of the game's would have, "" for the game's main one. */
    static String processOf(String type) {
        ActivityInfo info = type == null ? null : screen(type);
        return info == null || inItsProcess(info) ? "" : info.processName;
    }

    /** Not one that the game's manifest gives a process of its own. */
    static boolean inItsProcess(ComponentInfo part) { return part.processName == null || part.processName.equals(process); }

    // The names a manifest may have for each, then what such a headset says it is made as, and the inside name.
    private static final String[][] QUESTS = {{"quest", "Quest", "monterey"}, {"quest2 delmar hollywood", "Quest 2", "hollywood"},
            {"quest3 eureka", "Quest 3", "eureka"}, {"quest3s panther", "Quest 3S", "panther"}, {"questpro cambria seacliff", "Quest Pro", "seacliff"},
            {"", "Pacific", "pacific"}};
    private static final int[] FAVOURITES = {2, 3, 4, 5, 1};

    /** Which headset the game is told of, as the headset's own system chooses it: one that the game's manifest lists, the
     *  Quest 2 where it may be. 1 to 3 are the Quests, 4 is the 3S and 5 the Pro; 6 is the Oculus Go of before. The player may want another:
     *  some games list a Quest 2 and turn it away. */
    static int headset() {
        int wanted = game == null ? 0 : game.headset();
        if (wanted > 0 && wanted <= QUESTS.length) return wanted;
        // The player may have chosen two controllers for it all the same (PhoneSettings.hands): then it is a Quest's.
        if (about != null && takesRemote() && current.getSharedPreferences("flat_phone", MODE_PRIVATE).getInt("hands", 2) == 2) return 6;
        Bundle notes = about == null ? null : about.applicationInfo.metaData;
        String list = notes == null ? null : notes.getString("com.oculus.supportedDevices");
        if (list == null) return 2;
        List<String> all = Arrays.asList(list.toLowerCase(Locale.ROOT).split("[|, ]+"));
        for (int one : FAVOURITES) for (String name : QUESTS[one - 1][0].split(" ")) if (all.contains(name)) return one;
        return 2;
    }
    /** Whether the game's manifest asks for a headset's keyboard over its picture. */
    static boolean takesKeyboard() {
        if (about.reqFeatures != null) for (FeatureInfo f : about.reqFeatures) if ("oculus.software.overlay_keyboard".equals(f.name)) return true;
        return false;
    }

    /** Made for the one simple remote of Gear VR and Oculus Go: of the older system's games, those for a Quest say that they follow the player's steps. */
    static boolean takesRemote() {
        if (!game.old || about.applicationInfo.metaData.containsKey("com.oculus.supportedDevices")) return false;
        if (about.reqFeatures != null) for (FeatureInfo f : about.reqFeatures) if ("android.hardware.vr.headtracking".equals(f.name)) return false;
        return true;
    }
    static String headsetName() { return QUESTS[headset() - 1][1]; }
    static String headsetInside() { return QUESTS[headset() - 1][2]; }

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
        if (intent.hasExtra(PANEL)) return toPanel(intent);
        ComponentName to = intent.getComponent();
        // The phone's settings know this app: "all files for me", as some games ask by themselves.
        Uri page = intent.getData();
        if (page != null && "package".equals(page.getScheme()) && about.packageName.equals(page.getSchemeSpecificPart()))
            return new Intent(intent).setData(Uri.fromParts("package", ours, null));
        // Whichever of its screens answers to it; "this app, from the start", as games ask when they want to be started again.
        if (to == null && about.packageName.equals(intent.getPackage())) {
            ActivityInfo own = Intent.ACTION_MAIN.equals(intent.getAction()) ? null : packages.screenFor(intent);
            if (own != null || Intent.ACTION_MAIN.equals(intent.getAction())) to = new ComponentName(about.packageName, own != null ? own.name : game.screen);
        }
        if (!isGame(to)) return intent;
        ActivityInfo info = screen(ClassMaker.parent(to.getClassName()));
        if (info == null) return intent;
        if (!inItsProcess(info) && startsAnew(intent, info)) return anew(intent);
        String type = info.targetActivity != null ? info.targetActivity : info.name;
        if (PhoneScreen.isOver(processOf(type))) return anew(intent, type).putExtra(MainActivity.BEHIND, PhoneScreen.comesBack(processOf(type)));
        String place = Parts.placeOfScreen(game, type), wrong = Children.wrong(game, type);
        if (place == null || wrong != null) {
            Report.step("screen " + type + " cannot be opened: " + (wrong != null ? wrong : "there are too many"));
            return intent;
        }
        Running.askAgain(current.getBaseContext().getDataDir());  // some end their process now, to go on with a new one
        Intent out = new Intent(intent).setPackage(null).setComponent(new ComponentName(ours, place));
        if (info.launchMode == ActivityInfo.LAUNCH_SINGLE_TOP) out.addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
        else if (info.launchMode != ActivityInfo.LAUNCH_MULTIPLE) out.addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        if ((info.flags & ActivityInfo.FLAG_NO_HISTORY) != 0) out.addFlags(Intent.FLAG_ACTIVITY_NO_HISTORY);
        PhoneScreen.calls(out);
        return out;
    }

    // From VR a game goes back to its flat screen through a headset's Home, which opens what this holds. A phone's does not, and Android
    // knows no screen of the game: it is opened right away.
    private static final String PANEL = "extra_launch_in_home_pending_intent";
    private static Intent toPanel(Intent home) {
        ActivityInfo flat = null;
        try {
            flat = heldBy(home.getParcelableExtra(PANEL));
        } catch (RuntimeException e) {
            Report.failure("the game's flat screen is not known", e);
        }
        if (flat == null) flat = packages.screenFor(new Intent(Intent.ACTION_MAIN).addCategory("com.oculus.intent.category.2D"));
        if (flat == null) flat = screen(game.screen);
        // Most look for this error, where there is no such Home, and open the screen by themselves then.
        if (flat == null || PhoneScreen.shows(flat.targetActivity != null ? flat.targetActivity : flat.name)) throw new ActivityNotFoundException("nothing opens this game's flat screen");
        Report.step("back from VR to screen " + flat.name);
        return toScreen(new Intent(Intent.ACTION_MAIN).setComponent(new ComponentName(about.packageName, flat.name)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }
    // Android does not tell what one holds, but gives the same one again for the same.
    private static ActivityInfo heldBy(PendingIntent held) {
        if (held == null || about.activities == null) return null;
        for (ActivityInfo one : about.activities)
            for (String action : new String[] {null, Intent.ACTION_MAIN, Intent.ACTION_VIEW})
                for (String category : new String[] {null, Intent.CATEGORY_LAUNCHER, "com.oculus.intent.category.2D"})
                    for (int kind : new int[] {PendingIntent.FLAG_IMMUTABLE, Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0}) {
                        Intent like = new Intent(action).setComponent(new ComponentName(about.packageName, one.name));
                        if (category != null) like.addCategory(category);
                        if (held.equals(PendingIntent.getActivity(current.getBaseContext(), 0, like, PendingIntent.FLAG_NO_CREATE | kind))) return one;
                    }
        return null;
    }

    // Some start themselves anew through a screen in a process of its own, which ends the game's by its number and calls for the first
    // screen again. Here that would be its own. The library does it instead (MainActivity). The number alone does not tell: other screens
    // of that kind get it, too, and have work to do before (The House of the Dead VR's looks for a file).
    private static final String[] ANEW = {"phoenix_restart_intents", "phoenix_restart_intent"};
    private static final Pattern ONLY_ANEW = Pattern.compile("(?i)re_?(start|launch|boot|birth)|phoenix");
    private static boolean startsAnew(Intent intent, ActivityInfo screen) {
        Bundle with = intent.getExtras();
        if (with == null) return false;
        for (String key : ANEW) if (with.containsKey(key)) return true;
        if ((screen.flags & ActivityInfo.FLAG_NO_HISTORY) == 0 && !ONLY_ANEW.matcher(screen.name.substring(screen.name.lastIndexOf('.') + 1)).find()) return false;
        for (String key : with.keySet()) if (Integer.valueOf(Process.myPid()).equals(with.get(key))) return true;
        return false;
    }
    private static Intent anew(Intent intent) {
        Report.step("the game starts itself anew");
        Bundle handed = new Bundle(), with = intent.getExtras();
        for (String key : with.keySet()) {
            Object held = with.get(key);
            if (held instanceof List && !((List<?>) held).isEmpty()) held = ((List<?>) held).get(0);
            if (held instanceof Intent && ((Intent) held).getExtras() != null) handed = ((Intent) held).getExtras();
        }
        return library(handed);
    }
    /** A new process that begins with this screen of the game's, and what came with the call for it. */
    static Intent anew(Intent intent, String type) {
        Report.step("the game goes on in a new process, with " + type);
        Bundle with = intent.getExtras();
        Intent call = new Intent(intent.getAction()).setDataAndType(intent.getData(), intent.getType());
        if (intent.getCategories() != null) for (String one : intent.getCategories()) call.addCategory(one);
        return library(with == null ? new Bundle() : with).putExtra(MainActivity.SCREEN, type).putExtra(MainActivity.CALL, call);
    }
    private static Intent library(Bundle handed) {
        Running.anew(current.getBaseContext().getDataDir());
        return new Intent().setClassName(ours, MainActivity.class.getName()).putExtra(MainActivity.ANEW, handed).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
    }

    private static Intent toService(Intent intent) {
        if (intent == null || game == null) return intent;
        ComponentName to = intent.getComponent();
        // Not there for a game (GamePackages): Android itself says so, and keeps account of what the game must let go of.
        if (GamePackages.isGoogles(to != null ? to.getPackageName() : intent.getPackage())) return new Intent(intent).setPackage(null).setComponent(new ComponentName(ours, "none"));
        if (to == null && about.packageName.equals(intent.getPackage())) {
            ServiceInfo own = packages.serviceFor(intent);
            if (own != null) to = new ComponentName(about.packageName, own.name);
        }
        if (!isGame(to)) return intent;
        String type = ClassMaker.parent(to.getClassName()), place = Parts.placeOfService(game, type), wrong = Children.wrong(game, type);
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
        Bundle handed = out.getBundleExtra(MainActivity.ANEW);  // by the game to itself, before it was started anew
        if (handed != null) {
            handed.setClassLoader(GameContext.class.getClassLoader());
            out.removeExtra(MainActivity.ANEW);
            out.putExtras(handed);
        }
        return out;
    }

    // From the application or a service a screen needs a task to begin in. Android 7 and 8, which many games were made for, took one for
    // granted; a program as new as this one has to say so.
    private static Intent begun(Intent intent) { return intent == null || (intent.getFlags() & Intent.FLAG_ACTIVITY_NEW_TASK) != 0 ? intent : new Intent(intent).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK); }
    // Some have a helper that calls for the game again and again when it does not see it (VR Group Videoplayer).
    private static boolean comesBack(Intent to) {
        if (to == null || to.getComponent() == null || Parts.screenAt(game, to.getComponent().getClassName()) == null || !Running.isAway(current.getBaseContext().getDataDir())) return false;
        Report.step("the player is elsewhere: a screen of the game's is not opened");
        PhoneScreen.answered();
        return true;
    }
    @Override public void startActivity(Intent intent) { startActivity(intent, null); }
    @Override public void startActivity(Intent intent, Bundle options) {
        Intent to = toScreen(intent);
        if (!comesBack(to)) super.startActivity(begun(to), options);
    }
    @Override public void startActivities(Intent[] intents) { startActivities(intents, null); }
    @Override public void startActivities(Intent[] intents, Bundle options) {
        Intent[] all = new Intent[intents.length];
        for (int i = 0; i < all.length; i++) all[i] = toScreen(intents[i]);
        super.startActivities(all, options);
    }
    private static ComponentName started(Intent asked, ComponentName place) { return place == null || !isGame(asked.getComponent()) ? place : asked.getComponent(); }
    @Override public ComponentName startService(Intent service) { return started(service, super.startService(toService(service))); }
    // Android ends an app that promises such a service and does not keep it, for whatever reason. In front of the player none has to be promised.
    @Override public ComponentName startForegroundService(Intent service) {
        Intent to = toService(service);
        try {
            return started(service, super.startService(to));
        } catch (IllegalStateException inTheBackground) {
            return started(service, super.startForegroundService(to));
        }
    }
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
            // Nor is it Android when a method of its class is native: a mod has put one of its own there (Frida), and asks from that.
            if (f.isNativeMethod()) return false;
            // Its bridge to Java runs a mod's first code inside this method, and from Android 17 on not every version of it looks native there.
            if (type.equals("android.app.ActivityThread") && f.getMethodName().equals("getPackageInfo")) return false;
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
    @Override public ApplicationInfo getApplicationInfo() { return older != null && fragmentsAsk() ? older : about.applicationInfo; }
    // Unity's older versions ask for permissions through a fragment, and wait for the answer. Since Android 8 its kind is refused to games
    // that say they know that Android; the headsets of that time ran an earlier one. So for this alone they are of its age.
    private static ApplicationInfo older;
    private static boolean fragmentsAsk() {
        StackTraceElement[] all = new Throwable().getStackTrace();
        for (int i = 0; i < all.length && i < 8; i++) if (all[i].getClassName().equals("android.app.FragmentManagerImpl")) return true;
        return false;
    }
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
    /** To know the player's room, which is a made-up one here (scene.cpp). */
    static boolean asksForRoom() { return asks("com.oculus.permission.USE_SCENE"); }
    /** To mark places in it, as a game does that pins its board to a table. */
    static boolean asksForMarks() { return asks("com.oculus.permission.USE_ANCHOR_API"); }
    private static boolean asks(String permission) {
        if (about == null || about.requestedPermissions == null) return false;
        // A headset's own have two names, an older and a newer one, and a game may name the one and ask for the other.
        String other = permission.startsWith("com.oculus.") ? "horizonos." + permission.substring(11) : permission.startsWith("horizonos.") ? "com.oculus." + permission.substring(10) : permission;
        return Arrays.asList(about.requestedPermissions).contains(permission) || Arrays.asList(about.requestedPermissions).contains(other);
    }

    private static boolean isOwn(String permission) { return permission != null && permission.startsWith(about.packageName + "."); }
    // A headset's own, about things that are this app's to give here: the made-up room, and the player's bare hands.
    // Android does not know them, and would say no without a word to the player.
    private static final List<String> HEADSETS = Arrays.asList("USE_SCENE", "USE_ANCHOR_API", "HAND_TRACKING", "RENDER_MODEL");
    static boolean isHeadsets(String permission) { return namesHeadsets(permission) && HEADSETS.contains(permission.substring(permission.lastIndexOf('.') + 1)); }
    /** Any that only a headset has and the game's manifest names. */
    static boolean namesHeadsets(String permission) {
        return permission != null && (permission.startsWith("com.oculus.permission.") || permission.startsWith("horizonos.permission.")) && asks(permission);
    }
    /** Android's answer is about this app. It knows nothing of the game's own permissions, and gives files under a newer one than older games ask for. */
    static int allowed(String permission, int answer) {
        // An Unreal game's are led to a folder of its own (paths.cpp), for which nobody has to be asked.
        boolean files = (android.Manifest.permission.READ_EXTERNAL_STORAGE.equals(permission) || android.Manifest.permission.WRITE_EXTERNAL_STORAGE.equals(permission))
                && (Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager() || game != null && game.leadsUnreal());
        return isOwn(permission) || isHeadsets(permission) || files ? PackageManager.PERMISSION_GRANTED : answer;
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
    /** Its folders in the phone's storage; null while that is away. */
    File outside() {
        File root = getBaseContext().getExternalFilesDir(null);
        if (root == null) return null;
        File home = new File(root, "games/" + game.name);
        for (String kind : new String[] {"files", "cache", "obb"}) made(new File(home, kind));
        return home;
    }
    private File outside(String kind, String type) {
        File home = outside();
        if (home == null) return null;
        File folder = new File(home, kind);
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
    // Older games let everybody read them, which Android now answers with an error.
    @Override public SharedPreferences getSharedPreferences(String name, int mode) {
        return super.getSharedPreferences(game.name + "+" + name, mode & ~(MODE_WORLD_READABLE | MODE_WORLD_WRITEABLE));
    }
    @Override public boolean deleteSharedPreferences(String name) {
        return super.deleteSharedPreferences(game.name + "+" + name);
    }

    // --- Contexts made from this one ---------------------------------------------------
    @Override public Context createPackageContext(String name, int flags) throws PackageManager.NameNotFoundException {
        // The Platform SDK in a game looks here for the rest of itself, and gets ours, which says that nobody is
        // signed in to Meta (EntryPoint). Asked in any other way, that app is not installed.
        if (GamePackages.isGoogles(name)) throw new PackageManager.NameNotFoundException(name);
        boolean platform = name.equals("com.oculus.horizon") && (flags & CONTEXT_INCLUDE_CODE) != 0;
        return name.equals(game.name) || platform ? this : super.createPackageContext(name, flags);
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
