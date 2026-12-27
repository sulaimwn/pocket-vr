// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.Application;
import android.app.NativeActivity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Bitmap;
import android.graphics.PixelFormat;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Choreographer;
import android.view.Display;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.File;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Proxy;
import java.util.HashMap;
import java.util.HashSet;
import java.util.IdentityHashMap;
import java.util.Map;
import java.util.Set;

/**
 * Shows the opened game. Its own Android screens (a set-up, a question) are seen
 * and touched as they are. Once it plays in VR, a window over the screen that does
 * holds the picture the phone runtime draws and the touch controls, and the phone's
 * sensors and a gamepad's input go to the game. The game's own window stays behind
 * it, focused, as the game expects.
 */
final class PhoneScreen implements Application.ActivityLifecycleCallbacks, SurfaceHolder.Callback, Choreographer.FrameCallback, PhoneControls.Host {
    private static PhoneScreen instance;

    private final Context context;
    private final PhoneSettings settings;
    private final Feel feel;
    private Activity front;          // the game's screen the player sees
    private boolean seen;            // there was one
    private Activity activity;       // the one our window is over
    private FrameLayout root;        // our window
    private View words;              // shown until the game's first picture, before VR in a window of their own
    private Activity wordsOver;
    private PhoneControls controls;
    private PadEditor editor;
    private View menu;
    private Surface picture;
    private long padTime;
    private float padX, padY;        // the gamepad's right stick, when it looks

    private PhoneScreen(Context context) {
        this.context = context;
        settings = new PhoneSettings(context);
        feel = new Feel(context, settings);
    }

    /** Before any of the game's code runs. Does nothing in a game adapted for a headset. */
    @SuppressWarnings("deprecation")
    static void start(Context context) {
        if (instance != null || !(context.getApplicationContext() instanceof Application)) return;
        if (!PhoneRuntime.load(context)) return;
        Application application = (Application) context.getApplicationContext();
        instance = new PhoneScreen(application);
        DisplayMetrics size = new DisplayMetrics();
        DisplayManager displays = (DisplayManager) context.getSystemService(Context.DISPLAY_SERVICE);
        displays.getDisplay(Display.DEFAULT_DISPLAY).getRealMetrics(size);
        int width = Math.max(size.widthPixels, size.heightPixels), height = Math.min(size.widthPixels, size.heightPixels);
        // The game draws each eye this large; the screen scales it.
        int lines = Math.min(height, instance.settings.lines);
        PhoneRuntime.start(Math.round((float) lines * width / height), lines);
        PhoneRuntime.keep(new File(context.getDataDir(), "marks").getPath());
        // Before the game runs: a native activity's own thread is at work while Android still makes its screen.
        homes(context);
        instance.settings.apply();
        application.registerActivityLifecycleCallbacks(instance);
    }

    /** For a process of the game's without a screen: only its calls for files are led. */
    static void lead(Context context) {
        if (context.getApplicationContext() instanceof Application && PhoneRuntime.load(context)) homes(context);
    }
    private static void homes(Context context) {
        if (GameContext.game() != null) {
            File outside = GameContext.current().outside();
            PhoneRuntime.homes(GameContext.game().name, outside == null ? "" : outside.getPath(), context.getDataDir().getPath(), context.getApplicationInfo().nativeLibraryDir,
                    GameContext.game().leadsUnreal() && Extra.ledUnreal(context, outside), GameContext.about().applicationInfo.targetSdkVersion);
        }
        PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir);
    }

    // --- The window ---------------------------------------------------------------

    // A screen that the game has called for, which Android makes a little later.
    private static volatile long called;
    private static volatile Intent wanted;
    static void calls(Intent screen) {
        wanted = screen;
        called = android.os.SystemClock.uptimeMillis();
    }
    /** It is there: made now, or an older one that only comes to the front. */
    static void answered() {
        called = 0;
        wanted = null;
    }
    private static boolean awaits() { return called != 0 && android.os.SystemClock.uptimeMillis() - called < 10_000; }

    private boolean quits;
    /** Whether nothing of the game would be left without the screen that goes. */
    static boolean leaves() { return instance == null || instance.quits || instance.alive <= 1 && !awaits(); }

    /** An error ends the game. Android's own way to do that is no part's end that another outlives. */
    static void crashes() { if (instance != null) instance.quits = true; }

    /** Whether the player sees this screen of the game right now. */
    static boolean shows(String type) { return instance != null && instance.front != null && ClassMaker.parent(instance.front.getClass().getName()).equals(type); }

    // Its maker may give a screen a process of its own: a set-up, which stays when the game beside it ends its. Here all are in one. So when
    // the game wants to end that, this looks which of its own ones it can mean: one whose last screen went just now, while one of another is
    // there. One that went long ago is not meant: then the player quits the game.
    private final Map<Activity, String> there = new IdentityHashMap<>();  // its screens, each with the process it would have
    private final Map<String, Long> begun = new HashMap<>();  // those processes, and since when none of their screens is there: 0 while one is
    private final Set<String> over = new HashSet<>();  // those that the game ended
    private static final long JUST_NOW = 5000;
    private long passedOver = -JUST_NOW;  // when it was last not let end one
    private volatile int endedSession;  // the VR of such a one, which goes on although nobody is there for it

    /** The game is about to end this process. True when it goes on instead, for a screen of another of the game's. Where it cannot, the
     *  library opens that screen in a new one. */
    static boolean outlives(boolean can) {
        PhoneScreen s = instance;
        if (s == null || s.quits) return false;
        Activity stays = null;
        Intent call = awaits() ? wanted : null;
        if (call != null && call.getComponent() == null) call = null;
        long now = android.os.SystemClock.uptimeMillis();
        synchronized (s.there) {
            Set<String> stay = new HashSet<>(), gone = new HashSet<>();
            for (Map.Entry<Activity, String> one : s.there.entrySet()) if (!one.getKey().isFinishing()) {
                stay.add(one.getValue());
                if (stays == null || one.getKey() == s.front) stays = one.getKey();
            }
            // One that was only called for is no reason to go on: Android makes it in the next process, where all is new.
            String coming = call == null ? null : GameContext.processOf(Parts.screenAt(GameContext.game(), call.getComponent().getClassName()));
            for (Map.Entry<String, Long> one : s.begun.entrySet())
                if (!stay.contains(one.getKey()) && !one.getKey().equals(coming) && (one.getValue() == 0 || now - one.getValue() < JUST_NOW)) gone.add(one.getKey());
            // Many end a process in both ways, one right after the other. The first was passed over, and the second does not come back.
            boolean second = !can && now - s.passedOver < JUST_NOW;
            if (stay.isEmpty() || gone.isEmpty() && !second) return false;
            s.over.addAll(gone);
            s.begun.keySet().removeAll(gone);
            if (can) {
                s.passedOver = now;
                String played = s.player == null ? null : s.there.get(s.player);
                if (played == null || gone.contains(played)) s.endedSession = PhoneRuntime.playing();
            }
        }
        Report.step("the game ended one of its processes, and goes on in another");
        if (can) return true;
        String next = call != null ? call.getComponent().getClassName() : place(stays);
        s.context.startActivity(GameContext.anew(call != null ? call : stays.getIntent(), Parts.screenAt(GameContext.game(), next)));
        android.os.SystemClock.sleep(300);  // until Android has heard of it
        return true;
    }
    /** Whether a screen of this one of its processes needs a new one here, because the game ended it. So does one that was not there yet when
     *  any was ended: what that left is still about, and some native code runs only once. */
    static boolean isOver(String process) {
        PhoneScreen s = instance;
        if (s == null) return false;
        synchronized (s.there) { return s.over.contains(process) || !s.over.isEmpty() && !s.begun.containsKey(process); }
    }
    /** The screen that the player sees while the game calls for one, null for none. If it stays, the player comes back to it. */
    static String caller() {
        Activity from = instance == null ? null : instance.front;
        return from == null || from.isFinishing() ? null : place(from);
    }

    // Android's list of what was open last shows the game under its own name and picture.
    private static ActivityManager.TaskDescription own;
    @SuppressWarnings("deprecation")
    private void describe(Activity a) {
        if (own != null) {
            a.setTaskDescription(own);
            return;
        }
        Handler main = new Handler(Looper.getMainLooper());
        new Thread(() -> {
            Context ours = GameContext.current().getBaseContext();
            Bitmap its = Icons.of(ours, GameContext.game()), picture = its != null ? its : Icons.drawn(ours.getApplicationInfo().loadIcon(ours.getPackageManager()));
            main.post(() -> {
                own = new ActivityManager.TaskDescription(GameContext.game().label, picture);
                if (!a.isFinishing() && !a.isDestroyed()) a.setTaskDescription(own);
            });
        }, "flat-picture").start();
    }

    @Override
    public void onActivityCreated(Activity a, Bundle state) {
        alive++;
        answered();
        PhoneRuntime.comes();
        synchronized (there) {
            String process = GameContext.processOf(Parts.screenAt(GameContext.game(), place(a)));
            there.put(a, process);
            begun.put(process, 0L);
        }
        describe(a);
        PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir);
        a.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    // Unity's screens load the engine in their own part of onCreate, after the above.
    @Override
    public void onActivityPostCreated(Activity a, Bundle state) { PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir); }

    @Override
    public void onActivityResumed(Activity a) {
        front = a;
        PhoneRuntime.comes();
        Running.inFront(GameContext.current().getBaseContext().getDataDir(), true);
        // Later, for until Android has heard of it, it would open the screen of a process that ends once more.
        if (!seen) new Handler(Looper.getMainLooper()).post(() -> Report.step(Running.IN_FRONT));
        seen = true;
        PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir);  // some load it on a thread of their own
        fresh = 2;
        wrapInput(a);
        if (firstAt != 0) {  // the time away does not count
            firstAt = System.nanoTime();
            firstCount = PhoneRuntime.pictures();
        }
        if (controls != null && a == activity) feel.on(a, controls);  // not for a page that the game opened over it
        else feel.stop();
        if (editor == null && settings.stale()) {  // it was changed in the library meanwhile
            settings.reload();
            if (controls != null) controls.load(settings.profile());
        }
        if (controls != null) controls.back();
        padTime = 0;
        Choreographer.getInstance().removeFrameCallback(this);
        Choreographer.getInstance().postFrameCallback(this);
    }

    // The game's screen that plays in VR is the one in front when that began. What it
    // opens over it later (a page, a question) is seen as it is.
    private Activity player;
    private int session;
    private boolean late;  // it only took over from the one that played, which was closing
    private void watch() {
        int now = PhoneRuntime.playing();
        if (now == endedSession) now = 0;
        if (now == 0 && late) {  // and it is a page of the game's own
            detach();
            player = null;
            late = false;
        }
        if (now == 0 || now == session && player != null && !player.isFinishing() && !player.isDestroyed()) return;
        late = now == session;
        session = now;
        player = front;
    }

    // Looks again until it is done: a screen's window gets its token a little after it
    // resumes, and VR begins when the game likes.
    private void show() {
        Activity a = front;
        if (a == null || a == activity || a.isFinishing() || a.isDestroyed()) return;
        IBinder token = a.getWindow().getDecorView().getWindowToken();
        if (token == null) return;
        try {
            if (a == player) {
                detach();
                attach(a, token);
            } else if (wordsOver != a && PhoneRuntime.pictures() == 0) {
                dropWords();
                words = words(a);
                WindowManager.LayoutParams params = params(token);
                params.width = params.height = WindowManager.LayoutParams.WRAP_CONTENT;
                params.flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
                params.gravity = Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL;
                params.y = Math.round(40 * a.getResources().getDisplayMetrics().density);
                a.getWindowManager().addView(words, params);
                wordsOver = a;
            }
        } catch (RuntimeException e) {
            Log.w("FlatPhone", "Could not show the game's picture", e);
        }
    }

    private static View words(Activity a) {
        TextView words = new TextView(a);
        words.setText("Starting the game...\nThis can take a minute.");
        words.setTextColor(0xffc0c0c0);
        words.setTextSize(16);
        words.setGravity(Gravity.CENTER);
        int edge = Math.round(12 * a.getResources().getDisplayMetrics().density);
        words.setPadding(2 * edge, edge, 2 * edge, edge);
        words.setBackgroundColor(0x99000000);
        return words;
    }

    // Which controls a game got, for a few seconds.
    private static View news(Activity a, String what) {
        Ui ui = new Ui(a);
        TextView words = ui.words(what, 15, Ui.TEXT, true);
        words.setPadding(ui.px(18), ui.px(10), ui.px(18), ui.px(10));
        words.setBackground(ui.round(0xd01c232a, 22));
        words.setTranslationY(-ui.px(26));
        words.setAlpha(0);
        words.animate().alpha(1).setStartDelay(1500).setDuration(300).withEndAction(() -> words.animate().alpha(0).setStartDelay(7000).setDuration(600)
                .withEndAction(() -> words.setVisibility(View.GONE)));
        return words;
    }

    private void dropWords() {
        if (wordsOver != null) remove(wordsOver, words);
        wordsOver = null;
        words = null;
    }

    private static void remove(Activity a, View window) {
        try {
            a.getWindowManager().removeViewImmediate(window);
        } catch (RuntimeException ignored) {
            // Its activity took it away.
        }
    }

    // A window of ours that belongs to the game's own.
    private static WindowManager.LayoutParams params(IBinder token) {
        WindowManager.LayoutParams params = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.TYPE_APPLICATION_PANEL,
                // Both of the first two: then the phone's keyboard comes over this window, and types into the game's.
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_ALT_FOCUSABLE_IM | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS | WindowManager.LayoutParams.FLAG_FULLSCREEN
                        | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED
                        | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON,
                PixelFormat.TRANSLUCENT);
        params.token = token;
        params.gravity = Gravity.TOP | Gravity.START;
        params.setTitle("Pocket VR");
        params.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30 ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        if (Build.VERSION.SDK_INT >= 30) params.setFitInsetsTypes(0);
        return params;
    }

    private void attach(Activity a, IBinder token) {
        root = new FrameLayout(a) {
            @Override
            public boolean dispatchGenericMotionEvent(MotionEvent event) {
                return onPadMotion(event) || super.dispatchGenericMotionEvent(event);
            }
        };
        SurfaceView view = new SurfaceView(a);
        view.getHolder().addCallback(this);
        controls = new PhoneControls(a, settings, this);
        root.addView(view);
        root.addView(controls);
        String news = settings.news();
        if (news != null) root.addView(news(a, news), new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER_HORIZONTAL | Gravity.BOTTOM));
        dropWords();
        if (PhoneRuntime.pictures() == 0) {
            words = words(a);
            root.addView(words, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT,
                    FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.CENTER));
        }
        hideBars(root);
        hideBars(a.getWindow().getDecorView());
        a.getWindowManager().addView(root, params(token));
        activity = a;
        feel.on(a, controls);
        Report.step("the game plays in VR");
    }

    private void detach() {
        if (root == null) return;
        closeMenu();
        remove(activity, root);
        if (editor != null) {
            PhoneRuntime.tries(false);
            settings.reload();
        }
        feel.on(null, null);
        editor = null;
        root = null;
        controls = null;
        activity = null;
    }

    @SuppressWarnings("deprecation")
    private static void hideBars(View view) {
        view.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    // For the report: when the first picture came, and how many a second there are after a while.
    private final long started = System.nanoTime();
    private long watched, looked, firstAt, touched;
    private int firstCount, noted;
    private boolean away;  // the player was, after it had shown pictures
    private void note(long time) {
        int count = PhoneRuntime.pictures();
        if (count > 0 && firstAt == 0) {
            firstAt = time;
            firstCount = count;
            Report.step("the game's picture is on the screen");
            if (words != null) words.setVisibility(View.GONE);
        }
        if (away && count > firstCount + 1) {
            away = false;
            Log.i("FlatPlay", "the game's picture is back");
        }
        double seconds = (time - firstAt) * 1e-9;
        if (firstAt == 0 || seconds < (noted == 0 ? 15 : 60 * noted) || noted > 5) return;
        noted++;
        Report.step(String.format(java.util.Locale.ROOT, "%.1f pictures a second in %.0f seconds", (count - firstCount) / seconds, seconds));
        firstAt = time;
        firstCount = count;
    }

    // Some games bring the phone's bars back. Those the player swiped in go by themselves and do not count.
    private void keepBarsHidden() {
        if (Build.VERSION.SDK_INT < 30 || activity == null) return;
        View decor = activity.getWindow().getDecorView();
        android.view.WindowInsets insets = decor.getRootWindowInsets();
        if (insets == null) return;
        // A headset shows a keyboard only to games that say they want its. Others open the phone's by the way (SDL), over themselves.
        if (insets.isVisible(android.view.WindowInsets.Type.ime()) && activity.hasWindowFocus() && !GameContext.takesKeyboard() && decor.getWindowInsetsController() != null)
            decor.getWindowInsetsController().hide(android.view.WindowInsets.Type.ime());
        if (!insets.isVisible(android.view.WindowInsets.Type.statusBars()) && !insets.isVisible(android.view.WindowInsets.Type.navigationBars())) return;
        activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN);
        hideBars(decor);
        android.view.WindowInsetsController bars = decor.getWindowInsetsController();
        if (bars == null) return;
        bars.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        bars.hide(android.view.WindowInsets.Type.systemBars());
    }

    @Override
    public void onActivityPaused(Activity a) {
        if (front != a) return;  // another of the game's screens took over
        front = null;
        fresh = 0;
        away = firstAt != 0;
        Running.inFront(GameContext.current().getBaseContext().getDataDir(), false);
        if (controls != null) controls.letGo(true);
        hats.clear();
        for (int i = 0; i < PhoneRuntime.BUTTONS; i++) PhoneRuntime.button(PhoneRuntime.GAMEPAD, i, 0);
        padX = padY = 0;
        feel.stop();
        Choreographer.getInstance().removeFrameCallback(this);
    }
    // Only now the game itself knows. A session that stops before that is a fault to Meta's samples, which then end.
    @Override
    public void onActivityPostPaused(Activity a) { if (front == null) PhoneRuntime.visible(false); }

    @Override
    public void onActivityDestroyed(Activity a) {
        if (a == activity) detach();
        if (a == wordsOver) dropWords();
        if (a == player) player = null;
        synchronized (there) {
            String process = there.remove(a);
            if (process != null && !there.containsValue(process)) begun.computeIfPresent(process, (one, since) -> android.os.SystemClock.uptimeMillis());
        }
        // A game that leaves for good often keeps its threads. The next one needs a process of its own.
        if (--alive > 0 || !a.isFinishing()) return;
        end(false);
    }

    // Its first screen may go once another is there, and is then gone as noHistory says.
    @Override
    public void onActivityStopped(Activity a) {
        ActivityInfo info = GameContext.screen(GameContext.game().screen);
        if (alive > 1 && info != null && (info.flags & ActivityInfo.FLAG_NO_HISTORY) != 0 && Parts.START.equals(place(a))) a.finish();
    }
    private final Touchpad touchpad = new Touchpad();
    private static String place(Activity a) { return a.getComponentName().getClassName(); }

    static final String LEFT = "the player left the game";
    private volatile int alive;
    private void end(boolean asked) {
        // Not from this thread, which the game can hold up.
        new Thread(() -> {
            // It may only be on its way from one screen to the next.
            for (int i = 0; (i < 10 || awaits()) && !asked; i++) {
                android.os.SystemClock.sleep(100);
                if (alive > 0) return;
                // The one that went may have taken it along with the task that they shared (super.finishAndRemoveTask in the game's own code).
                Intent again = wanted;
                if (i == 10 && again != null) context.startActivity(new Intent(again).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            }
            Report.step(asked ? LEFT : PhoneRuntime.pictures() > 0 ? "the game closed itself" : "the game closed itself before it showed a picture");
            Context app = GameContext.current().getBaseContext();
            Running.stopServices(app);
            Running.stopHelper(app);
            Running.end(app.getDataDir());  // this app's folder, not the game's
            android.os.SystemClock.sleep(asked ? 1500 : 500);
            android.os.Process.killProcess(android.os.Process.myPid());
        }, "flat-quit").start();
    }

    @Override public void onActivityStarted(Activity a) {}
    @Override public void onActivitySaveInstanceState(Activity a, Bundle state) {}

    @Override
    public void surfaceCreated(SurfaceHolder holder) {}

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        picture = holder.getSurface();
        requestRate();
        PhoneRuntime.surface(picture, width, height);
    }

    // The display follows the game's frame rate where it can.
    private void requestRate() {
        if (picture == null || Build.VERSION.SDK_INT < 30) return;
        try {
            picture.setFrameRate(settings.rate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
        } catch (RuntimeException ignored) {
            // Only a hint.
        }
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        picture = null;
        PhoneRuntime.surface(null, 0, 0);
    }

    // --- A gamepad -------------------------------------------------------------------

    // Its events go to the game's focused window; look at them on their way in.
    private void wrapInput(final Activity a) {
        Window window = a.getWindow();
        // A NativeActivity takes its input past the window. A game that plays in VR reads none there.
        if (a instanceof NativeActivity) window.takeInputQueue(null);
        final Window.Callback game = window.getCallback();
        if (game == null || Proxy.isProxyClass(game.getClass())) return;
        window.setCallback((Window.Callback) Proxy.newProxyInstance(PhoneScreen.class.getClassLoader(),
                new Class<?>[] {Window.Callback.class}, (proxy, method, arguments) -> {
                    if (a == activity && method.getName().equals("dispatchKeyEvent") && onKey((KeyEvent) arguments[0])) return true;
                    if (a == activity && method.getName().equals("dispatchGenericMotionEvent")
                            && onPadMotion((MotionEvent) arguments[0])) return true;
                    if (method.getName().equals("dispatchTouchEvent")) touched = System.nanoTime();
                    try {
                        return method.invoke(game, arguments);
                    } catch (InvocationTargetException e) {
                        throw e.getCause();
                    }
                }));
    }

    private static int padButton(int key) {
        switch (key) {
            case KeyEvent.KEYCODE_BUTTON_A: return PhoneRuntime.A;
            case KeyEvent.KEYCODE_BUTTON_B: return PhoneRuntime.B;
            case KeyEvent.KEYCODE_BUTTON_X: return PhoneRuntime.X;
            case KeyEvent.KEYCODE_BUTTON_Y: return PhoneRuntime.Y;
            case KeyEvent.KEYCODE_BUTTON_L1: return PhoneRuntime.LEFT_GRIP;
            case KeyEvent.KEYCODE_BUTTON_R1: return PhoneRuntime.RIGHT_GRIP;
            case KeyEvent.KEYCODE_BUTTON_L2: return PhoneRuntime.LEFT_TRIGGER;
            case KeyEvent.KEYCODE_BUTTON_R2: return PhoneRuntime.RIGHT_TRIGGER;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return PhoneRuntime.LEFT_STICK;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return PhoneRuntime.RIGHT_STICK;
            case KeyEvent.KEYCODE_BUTTON_START: return PhoneRuntime.MENU;
            default: return -1;
        }
    }

    private boolean onKey(KeyEvent event) {
        boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
        int button = padButton(event.getKeyCode());
        if (button >= 0) {
            // A pad that measures its triggers also reports them as keys: the measure counts.
            boolean measured = button == PhoneRuntime.LEFT_TRIGGER && leftTrigger(event.getDevice())
                    || button == PhoneRuntime.RIGHT_TRIGGER && rightTrigger(event.getDevice());
            if (!measured) PhoneRuntime.button(PhoneRuntime.GAMEPAD, button, down ? 1 : 0);
            // Let go, it opens the hand, also one that a tap on the screen or a move had closed.
            if (!down && controls != null && (button == PhoneRuntime.LEFT_GRIP || button == PhoneRuntime.RIGHT_GRIP)) controls.close(button == PhoneRuntime.LEFT_GRIP ? 0 : 1, false);
            return true;
        }
        String key = key(event.getKeyCode());
        if (key != null && controls != null && menu == null) {
            if (down && event.getRepeatCount() > 0) return controls.hasKey(key);
            if (controls.key(key, down)) return true;
        }
        // A pad's B is KEYCODE_BUTTON_B; Back is the phone's.
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK || event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_SELECT) {
            if (!down && !event.isCanceled()) {
                if (editor != null) editor.back();
                else if (menu == null) openMenu();
                else closeMenu();
            }
            return true;
        }
        return false;
    }

    // Those that games on a headset know nothing of: the player's own buttons can go by them (Profile.KEYS).
    static String key(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_VOLUME_UP: return "volume_up";
            case KeyEvent.KEYCODE_VOLUME_DOWN: return "volume_down";
            case KeyEvent.KEYCODE_DPAD_UP: return "dpad_up";
            case KeyEvent.KEYCODE_DPAD_DOWN: return "dpad_down";
            case KeyEvent.KEYCODE_DPAD_LEFT: return "dpad_left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "dpad_right";
            default: return null;
        }
    }
    // Most gamepads say it by an axis.
    private final Set<String> hats = new HashSet<>();
    private void hat(String key, boolean down) {
        if (down == hats.contains(key)) return;
        if (down) hats.add(key);
        else hats.remove(key);
        if (controls != null && menu == null) controls.key(key, down);
    }

    private static float axis(MotionEvent event, int axis) {
        float v = event.getAxisValue(axis);
        return Math.abs(v) < 0.12f ? 0 : v;
    }

    private static boolean has(InputDevice device, int axis, int other) {
        return device != null && (device.getMotionRange(axis, InputDevice.SOURCE_JOYSTICK) != null
                || device.getMotionRange(other, InputDevice.SOURCE_JOYSTICK) != null);
    }

    private static boolean leftTrigger(InputDevice device) {
        return has(device, MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_BRAKE);
    }

    private static boolean rightTrigger(InputDevice device) {
        return has(device, MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_GAS);
    }

    private boolean onPadMotion(MotionEvent event) {
        if ((event.getSource() & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK) return false;
        PhoneRuntime.stick(PhoneRuntime.GAMEPAD, 0, axis(event, MotionEvent.AXIS_X), -axis(event, MotionEvent.AXIS_Y));
        float x = axis(event, MotionEvent.AXIS_Z), y = -axis(event, MotionEvent.AXIS_RZ);
        float across = event.getAxisValue(MotionEvent.AXIS_HAT_X), upright = event.getAxisValue(MotionEvent.AXIS_HAT_Y);
        hat("dpad_left", across < -0.5f);
        hat("dpad_right", across > 0.5f);
        hat("dpad_up", upright < -0.5f);
        hat("dpad_down", upright > 0.5f);
        padX = settings.padLooks ? x : 0;
        padY = settings.padLooks ? y : 0;
        PhoneRuntime.stick(PhoneRuntime.GAMEPAD, 1, settings.padLooks ? 0 : x, settings.padLooks ? 0 : y);
        float left = Math.max(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE));
        float right = Math.max(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS));
        if (leftTrigger(event.getDevice())) PhoneRuntime.button(PhoneRuntime.GAMEPAD, PhoneRuntime.LEFT_TRIGGER, left);
        if (rightTrigger(event.getDevice())) PhoneRuntime.button(PhoneRuntime.GAMEPAD, PhoneRuntime.RIGHT_TRIGGER, right);
        return true;
    }

    // How many more frames until the window of the screen in front has its surface, and the game was told of it: Android makes it at the end
    // of the first. A headset's session is ready only then, and Meta's own samples, which many build on, stop when it is before.
    private int fresh;

    @Override
    public void doFrame(long time) {
        Choreographer.getInstance().postFrameCallback(this);
        if (fresh > 1) fresh--;
        else if (fresh == 1 && front != null && front.getWindow().getDecorView().isLaidOut()) {
            fresh = 0;
            PhoneRuntime.visible(true);
        }
        float dt = padTime == 0 ? 0 : Math.min((time - padTime) * 1e-9f, 0.05f);
        padTime = time;
        // Slow near the middle, 150 degrees a second at the edge.
        float speed = 2.6f * settings.lookSpeed * dt;
        if (time - watched > 100_000_000L) {
            watched = time;
            watch();
            show();
            if (activity != null && activity == front) feel.check();
            // Someone at work in the game's own screen does not need them, nor does a game that stays flat.
            if (wordsOver != null) {
                long now = System.nanoTime();
                words.setVisibility(touched != 0 && now - touched < 8_000_000_000L || now - started > 90_000_000_000L ? View.GONE : View.VISIBLE);
            }
        }
        if (activity == front && time - looked > 500_000_000L) {
            looked = time;
            keepBarsHidden();
            note(time);
        }
        if (activity != null) touchpad.follow(activity, PhoneRuntime.pad());
        if (padX != 0 || padY != 0)
            PhoneRuntime.look(-padX * Math.abs(padX) * speed, padY * Math.abs(padY) * speed * 0.7f);
    }

    // --- The menu --------------------------------------------------------------------

    @Override
    public void openMenu() {
        android.util.Log.i("FlatPlay", "the menu opens");
        if (menu != null || root == null || editor != null) return;
        controls.letGo(false);
        controls.setVisibility(View.GONE);
        // The game's theme may have no colours for the menu's switches.
        Context themed = new android.view.ContextThemeWrapper(activity, android.R.style.Theme_Material_NoActionBar);
        menu = PhoneMenu.create(themed, settings, new PhoneMenu.Host() {
            @Override
            public void close() {
                closeMenu();
            }

            @Override
            public void editLayout() {
                closeMenu();
                edit();
            }

            @Override
            public void profileChanged() {
                controls.load(settings.profile());
            }

            @Override
            public void quit() {
                // A game may never leave its activity: end it as swiping it away would.
                end(true);
                quits = true;
                closeMenu();
                Running.closeTasks(context);
            }

            @Override
            public void rateChanged() {
                requestRate();
            }
        });
        root.addView(menu);
        feel.rest(true);
    }

    // The buttons, changed over the running game.
    private void edit() {
        if (root == null || editor != null) return;
        Context themed = new android.view.ContextThemeWrapper(activity, android.R.style.Theme_Material_NoActionBar);
        // One of the player's own may be other games', too: what was changed for this game alone stays out of it.
        Profile now = settings.profile().builtIn ? settings.whole(controls.getWidth(), controls.getHeight(), controls.unit()) : settings.profile();
        editor = new PadEditor(themed, controls, now, null, changed -> {
            if (changed != null && !keep(changed)) {
                editor.goOn();
                return;
            }
            root.removeView(editor);
            editor = null;
            if (changed == null) settings.reload();
            controls.load(settings.profile());
        });
        root.addView(editor, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
    }

    // A built-in profile stays as it is: the game gets one of its own.
    private boolean keep(Profile changed) {
        File all = settings.appData();
        String was = changed.id;
        try {
            if (Profiles.builtIn(was) != null) {
                String name = Profiles.unusedName(all, Profiles.builtIn(was).name + " for " + settings.game().label);
                changed = changed.copy(Profiles.unused(all, name), name);
                Profiles.save(all, changed);
                Profiles.choose(all, settings.game().name, changed.id);
                settings.playWhole(changed);
            } else {
                Profiles.save(all, changed);
                settings.reload();
            }
            return true;
        } catch (java.io.IOException e) {
            Log.w("FlatPlay", "keeping the buttons", e);
            android.widget.Toast.makeText(context, "The buttons could not be saved: " + e.getMessage(), android.widget.Toast.LENGTH_LONG).show();
            return false;
        }
    }

    private void closeMenu() {
        if (menu == null) return;
        root.removeView(menu);
        feel.rest(false);
        menu = null;
        controls.setVisibility(View.VISIBLE);
        controls.layoutControls();
    }
}
