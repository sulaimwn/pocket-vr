package com.flatplay.lab;

import android.app.Activity;
import android.app.Application;
import android.app.Service;
import android.content.ContentProvider;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ProviderInfo;
import android.os.Build;
import android.os.Environment;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;

import java.io.File;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.Arrays;
import java.util.Collections;
import java.util.Set;
import java.util.WeakHashMap;

/**
 * What the child classes made for a game (ClassMaker) call. It is in the game's
 * loader, beside the game's own classes, in the :game and :helper processes only.
 */
public final class Shell {
    private Shell() {}

    /** Before the application of a game with a mod in it, whose script looks for its files with its first line. The rest comes when more is
     *  known of the game (PhoneScreen.homes). */
    public static void first(File data) {
        Game game = Game.selected(data);
        if (game == null || game.prepared) return;
        Report.resume(data);
        Report.step("there is a mod in it, made with Frida " + game.frida());
        try {
            System.loadLibrary("openxr_loader");
            File outside = new File(Environment.getExternalStorageDirectory(), "Android/data/" + data.getName() + "/files/games/" + game.name);
            PhoneRuntime.homes(game.name, outside.getPath(), game.data().getPath(), game.libraries().getPath(), false, Build.VERSION_CODES.Q);
            PhoneRuntime.loaded(game.libraries().getPath());
            PhoneRuntime.ahead();
        } catch (UnsatisfiedLinkError e) {
            Report.step("the mod begins before its files are found: " + e.getMessage());
        }
    }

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
            // Voice chat libraries choose the headset's microphone with calls that Android 10 and 11 do not have, and
            // games made for a later Android than the phone's bring helpers that count on it.
            String why = String.valueOf(cause.getMessage());
            if (thread != Looper.getMainLooper().getThread() && cause instanceof NoSuchMethodError && (why.contains("Landroid/media/AudioManager;")
                    || why.contains("Landroid/") && GameContext.about() != null && Build.VERSION.SDK_INT < GameContext.about().applicationInfo.minSdkVersion)) {
                Report.failure("a helper of the game's gave up in " + thread.getName(), error);
                return;
            }
            if (thread != Looper.getMainLooper().getThread() && isOfThePlace(cause)) {
                Report.failure("a helper of the game's gave up in " + thread.getName(), error);
                return;
            }
            Report.failure((helps() ? "a helper of the game's stopped with an error in " : "the game stopped with an error in ") + thread.getName(), error);
            PhoneScreen.crashes();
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

    /** Whether this is the second process, for services that the game's maker gave one of their own. There is no screen in it. */
    private static boolean helps() { return Application.getProcessName().endsWith(Game.HELPER); }

    /** Errors that the game meets only because it is not installed, or because this app is newer than it is. */
    private static boolean isOfThePlace(Throwable cause) {
        String why = String.valueOf(cause.getMessage()), game = GameContext.about() == null ? null : GameContext.about().packageName;
        if (cause instanceof IllegalArgumentException) return why.contains("one of FLAG_IMMUTABLE or FLAG_MUTABLE");
        if (cause instanceof SecurityException && game != null && GameContext.about().applicationInfo.targetSdkVersion < 31
                && (why.contains("permission.BLUETOOTH_") || why.contains("_EXACT_ALARM") || why.contains("Settings key"))) return true;
        return cause instanceof SecurityException && game != null && why.contains(game) && (why.contains("calling package") || why.contains("not belong") || why.contains("does not match"));
    }

    // One that came while Android made a screen or a service, or started it, leaves only half of it.
    private static boolean leavesHalf(Throwable error) {
        for (Throwable one = error; one != null; one = one.getCause()) {
            if (String.valueOf(one.getMessage()).startsWith("Unable to ")) return true;
            for (StackTraceElement at : one.getStackTrace()) if (at.getMethodName().equals("handleStartActivity")) return true;
        }
        return false;
    }

    /** The game's main thread goes on after such an error, which would end the game. Any other goes its way. */
    private static void goOn() {
        new Handler(Looper.getMainLooper()).post(() -> {
            for (int left = 20; ; left--) {
                try {
                    Looper.loop();
                    return;
                } catch (RuntimeException e) {
                    Throwable cause = e;
                    while (cause.getCause() != null) cause = cause.getCause();
                    if (left <= 0 || !isOfThePlace(cause) || leavesHalf(e)) throw e;
                    Report.failure("the game goes on after an error in main", e);
                }
            }
        });
    }

    // The headset this app stands in for: a Quest 2, which the older and the newer games know, or the
    // one a game is made for alone (GameContext.headset; runtime.cpp says the same). Unity's Oculus plugin and others ask who made the
    // device and close the game anywhere else, and engines choose their quality by its name.
    // Only this process sees it.
    private static void standIn() {
        String inside = GameContext.headsetInside();
        String[][] all = {{"MANUFACTURER", "Oculus"}, {"BRAND", "oculus"}, {"MODEL", GameContext.headsetName()}, {"DEVICE", inside}, {"PRODUCT", inside}};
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

    /** For com.oculus.platform.loader.EntryPoint. */
    public static long platform() { return PhoneRuntime.platform(); }

    /** The same for 32-bit games, from their translator (NativeLoader.platform). */
    public static volatile long platform32;

    /** For horizonos.supplement.hzplatformclientcore: a question to Meta's services, which nobody answers. */
    public static void refused(String request) {
        if (REFUSED.add(request)) PhoneRuntime.refused(request);
    }
    private static final java.util.Set<String> REFUSED = java.util.concurrent.ConcurrentHashMap.newKeySet();

    /** For the translator of 32-bit games: who it is, where its things are, whether the folder that Unreal's games share leads to its own, and
     *  which Android it was made for. */
    public static String[] environment() {
        GameContext game = GameContext.current();
        java.io.File outside = game.outside();
        return new String[] {game.getPackageName(), game.getPackageCodePath(), game.getApplicationInfo().nativeLibraryDir,
                game.getDataDir().getPath(), game.getCacheDir().getPath(), outside == null ? "" : outside.getPath(),
                GameContext.game().isUnreal() && Extra.ledUnreal(game.getBaseContext(), outside) ? "1" : "", Integer.toString(GameContext.about().applicationInfo.targetSdkVersion)};
    }

    public static void before(Application application) {
        if (GameContext.game() == null) return;
        if (helps()) {
            if (!GameContext.game().prepared) PhoneScreen.lead(application);
            goOn();
            return;
        }
        if (!GameContext.game().prepared) PhoneScreen.start(application);
        goOn();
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
            if (!info.enabled || !GameContext.inItsProcess(info)) continue;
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
    /** .NET makes its half of a screen or service from the constructor, but only for exactly its own class: here for the child of one. */
    public static void made(Object part) {
        Class<?> type = part.getClass().getSuperclass();
        String name = Children.half(GameContext.game(), type.getName());
        try {
            if (name != null && !name.isEmpty()) {
                Class.forName("mono.android.TypeManager", true, Shell.class.getClassLoader())
                        .getMethod("Activate", String.class, String.class, Object.class, Object[].class).invoke(null, name, "", part, new Object[0]);
                return;
            }
            // Its newest tools leave that to a native method of the class.
            for (Class<?> c = type; c != null; c = c.getSuperclass())
                for (Method m : c.getDeclaredMethods())
                    if (m.getName().startsWith("nctor_") && m.getParameterCount() == 0) {
                        m.setAccessible(true);
                        m.invoke(part);
                        return;
                    }
            Report.step(".NET has no half of " + type.getName());
        } catch (ReflectiveOperationException | RuntimeException | LinkageError e) {
            Report.failure(".NET has no half of " + type.getName() + " by the name " + name, e);
        }
    }

    public static Context wrap(Context base) { return GameContext.wrap(base); }

    /** A service that cannot begin here, for a reason that no headset has, is done; the game goes on without it. */
    public static void created(Service service) {
        if (calls(service, ClassMaker.CREATE, new Class<?>[0]) == GAVE_UP) service.stopSelf();
    }
    public static void begun(Service service, Intent intent, int flags, int id) {
        if (calls(service, ClassMaker.START, new Class<?>[] {Intent.class, int.class, int.class}, intent, flags, id) == GAVE_UP) service.stopSelf(id);
    }
    public static void destroyed(Service service) { calls(service, ClassMaker.DESTROY, new Class<?>[0]); }
    /** Who asks for a helper that gave up hears that there is none: half made, it would only fail with its next question. */
    public static IBinder bound(Service service, Intent intent) {
        return calls(service, ClassMaker.BIND, new Class<?>[] {Intent.class}, intent) instanceof IBinder own ? own : null;
    }
    private static final Object GAVE_UP = new Object();
    private static final Set<Service> gone = Collections.newSetFromMap(new WeakHashMap<>());
    private static Object calls(Service service, String own, Class<?>[] takes, Object... with) {
        if (gone.contains(service)) return GAVE_UP;
        try {
            return service.getClass().getMethod(own, takes).invoke(service, with);
        } catch (InvocationTargetException e) {
            Throwable first = e.getCause(), cause = first;
            while (cause.getCause() != null) cause = cause.getCause();
            if (!isOfThePlace(cause)) throw Shell.<RuntimeException>any(first);
            Report.failure("a helper of the game's gave up: " + ClassMaker.parent(service.getClass().getName()), first);
            gone.add(service);
            return GAVE_UP;
        } catch (ReflectiveOperationException never) {
            throw new IllegalStateException(never);
        }
    }
    // As it came, also where Java wants it to be declared.
    @SuppressWarnings("unchecked") private static <E extends Throwable> E any(Throwable error) throws E { throw (E) error; }

    public static void before(Activity screen) {
        String type = ClassMaker.parent(name(screen));
        ActivityInfo info = GameContext.screen(type);
        int theme = info != null && info.theme != 0 ? info.theme : GameContext.about().applicationInfo.theme;
        if (theme != 0) screen.setTheme(theme);
        if (info != null) screen.setTitle(info.loadLabel(GameContext.current().getPackageManager()));  // not this app's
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

    public static Intent[] sent(Intent[] intents) {
        if (intents == null) return null;
        Intent[] all = new Intent[intents.length];
        for (int i = 0; i < all.length; i++) all[i] = GameContext.toScreen(intents[i]);
        return all;
    }

    /** Whether a screen that wants to be gone with its whole task may take that along. On a headset the game's flat start screen has one of
     *  its own, and the screen in VR that it has just called for another; here all are in one, and it goes alone. Not by its own finish(),
     *  which some games have call for this again. */
    public static boolean leaves(Activity screen) {
        if (!screen.isTaskRoot() || PhoneScreen.leaves()) return true;
        try {
            screen.setResult(Activity.RESULT_CANCELED, null);
            screen.finishAffinity();  // it ends what is below as well, and there is nothing
        } catch (IllegalStateException e) {
            Report.failure("a screen stays", e);
        }
        return false;
    }

    /** The same on its arrival, as the game sent it. */
    public static Intent received(Intent intent) {
        PhoneScreen.answered();
        return GameContext.received(intent);
    }

    /** The answers to what a game asked the player: Android refuses what it does not know, and some of that is this app's to give. */
    public static int[] allowed(String[] permissions, int[] answers) {
        for (int i = 0; i < answers.length; i++) answers[i] = GameContext.allowed(permissions[i], answers[i]);
        return answers;
    }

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
