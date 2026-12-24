// SPDX-License-Identifier: GPL-3.0-or-later
package com.flatplay.lab;

import android.app.Activity;
import android.app.Application;
import android.app.NativeActivity;
import android.content.Context;
import android.content.pm.ActivityInfo;
import android.graphics.PixelFormat;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.os.IBinder;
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

/**
 * Shows the opened game. Its own Android screens (a set-up, a question) are seen
 * and touched as they are. Once it plays in VR, a window over the screen that does
 * holds the picture the phone runtime draws and the touch controls, and the phone's
 * gyroscope and a gamepad's input go to the game. The game's own window stays behind
 * it, focused, as the game expects.
 */
final class PhoneScreen implements Application.ActivityLifecycleCallbacks, SurfaceHolder.Callback, SensorEventListener,
        Choreographer.FrameCallback, PhoneControls.Host {
    private static PhoneScreen instance;

    private final Context context;
    private final PhoneSettings settings;
    private final SensorManager sensors;
    private Activity front;          // the game's screen the player sees
    private Activity activity;       // the one our window is over
    private FrameLayout root;        // our window
    private View words;              // shown until the game's first picture, before VR in a window of their own
    private Activity wordsOver;
    private PhoneControls controls;
    private View menu;
    private Surface picture;
    private long gyroTime, padTime;
    private float padX, padY;        // the gamepad's right stick, when it looks

    private PhoneScreen(Context context) {
        this.context = context;
        settings = new PhoneSettings(context);
        sensors = (SensorManager) context.getSystemService(Context.SENSOR_SERVICE);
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
        if (GameContext.game() != null) {
            File outside = GameContext.current().outside();
            PhoneRuntime.homes(GameContext.game().name, outside == null ? "" : outside.getPath(), context.getDataDir().getPath(), context.getApplicationInfo().nativeLibraryDir,
                    GameContext.game().leadsUnreal() && Extra.ledUnreal(context, outside));
        }
        // Before the game runs: a native activity's own thread is at work while Android still makes its screen.
        PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir);
        instance.settings.apply();
        application.registerActivityLifecycleCallbacks(instance);
    }

    // --- The window ---------------------------------------------------------------

    @Override
    public void onActivityCreated(Activity a, Bundle state) {
        alive++;
        PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir);
        a.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    // Unity's screens load the engine in their own part of onCreate, after the above.
    @Override
    public void onActivityPostCreated(Activity a, Bundle state) { PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir); }

    @Override
    public void onActivityResumed(Activity a) {
        front = a;
        PhoneRuntime.loaded(context.getApplicationInfo().nativeLibraryDir);  // some load it on a thread of their own
        PhoneRuntime.visible(true);
        wrapInput(a);
        gyroTime = 0;
        if (firstAt != 0) {  // the time away does not count
            firstAt = System.nanoTime();
            firstCount = PhoneRuntime.pictures();
        }
        if (sensors != null) {
            Sensor gyro = sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE);
            if (gyro != null) sensors.registerListener(this, gyro, SensorManager.SENSOR_DELAY_GAME);
        }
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
        Report.step("the game plays in VR");
    }

    private void detach() {
        if (root == null) return;
        closeMenu();
        remove(activity, root);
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
    private void note(long time) {
        int count = PhoneRuntime.pictures();
        if (count > 0 && firstAt == 0) {
            firstAt = time;
            firstCount = count;
            Report.step("the game's picture is on the screen");
            if (words != null) words.setVisibility(View.GONE);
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
        if (controls != null) controls.letGo();
        for (int i = 0; i < PhoneRuntime.BUTTONS; i++) PhoneRuntime.button(PhoneRuntime.GAMEPAD, i, 0);
        padX = padY = 0;
        PhoneRuntime.visible(false);
        if (sensors != null) sensors.unregisterListener(this);
        Choreographer.getInstance().removeFrameCallback(this);
    }

    @Override
    public void onActivityDestroyed(Activity a) {
        if (a == activity) detach();
        if (a == wordsOver) dropWords();
        if (a == player) player = null;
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
            for (int i = 0; i < 10 && !asked; i++) {
                android.os.SystemClock.sleep(100);
                if (alive > 0) return;
            }
            Report.step(asked ? LEFT : PhoneRuntime.pictures() > 0 ? "the game closed itself" : "the game closed itself before it showed a picture");
            Context app = GameContext.current().getBaseContext();
            Running.stopServices(app);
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

    // --- The gyroscope --------------------------------------------------------------

    @Override
    public void onSensorChanged(SensorEvent event) {
        long last = gyroTime;
        gyroTime = event.timestamp;
        int wrist = controls == null ? -1 : controls.wrist();
        if (!settings.gyro && wrist < 0 || last == 0 || menu != null || activity == null) return;
        float dt = Math.min((event.timestamp - last) * 1e-9f, 0.05f);
        // The sensor's axes are the phone's, held upright; the game is held on its side.
        int rotation = activity.getWindowManager().getDefaultDisplay().getRotation();
        float x = event.values[0], y = event.values[1];
        float yaw = rotation == Surface.ROTATION_90 ? x : rotation == Surface.ROTATION_270 ? -x : y;
        float pitch = rotation == Surface.ROTATION_90 ? -y : rotation == Surface.ROTATION_270 ? y : x;
        if (wrist >= 0) PhoneRuntime.turn(wrist, pitch * dt * settings.wristSpeed, yaw * dt * settings.wristSpeed, event.values[2] * dt * settings.wristSpeed);
        else PhoneRuntime.look(yaw * dt, pitch * dt);
    }

    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}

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
            return true;
        }
        // A pad's B is KEYCODE_BUTTON_B; Back is the phone's.
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK || event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_SELECT) {
            if (!down && !event.isCanceled()) {
                if (menu == null) openMenu();
                else closeMenu();
            }
            return true;
        }
        return false;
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
        padX = settings.padLooks ? x : 0;
        padY = settings.padLooks ? y : 0;
        PhoneRuntime.stick(PhoneRuntime.GAMEPAD, 1, settings.padLooks ? 0 : x, settings.padLooks ? 0 : y);
        float left = Math.max(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE));
        float right = Math.max(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS));
        if (leftTrigger(event.getDevice())) PhoneRuntime.button(PhoneRuntime.GAMEPAD, PhoneRuntime.LEFT_TRIGGER, left);
        if (rightTrigger(event.getDevice())) PhoneRuntime.button(PhoneRuntime.GAMEPAD, PhoneRuntime.RIGHT_TRIGGER, right);
        return true;
    }

    @Override
    public void doFrame(long time) {
        Choreographer.getInstance().postFrameCallback(this);
        float dt = padTime == 0 ? 0 : Math.min((time - padTime) * 1e-9f, 0.05f);
        padTime = time;
        // Slow near the middle, 150 degrees a second at the edge.
        float speed = 2.6f * settings.lookSpeed * dt;
        if (time - watched > 100_000_000L) {
            watched = time;
            watch();
            show();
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
        if (menu != null || root == null) return;
        controls.letGo();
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
                PhoneControls c = controls;
                closeMenu();
                if (c != null) c.setEditing(true);
            }

            @Override
            public void quit() {
                Activity a = activity;
                // A game may never leave its activity: end it as swiping it away would.
                end(true);
                closeMenu();
                if (a != null) a.finishAndRemoveTask();
            }

            @Override
            public void rateChanged() {
                requestRate();
            }
        });
        root.addView(menu);
    }

    private void closeMenu() {
        if (menu == null) return;
        root.removeView(menu);
        menu = null;
        controls.setVisibility(View.VISIBLE);
        controls.layoutControls();
    }
}
