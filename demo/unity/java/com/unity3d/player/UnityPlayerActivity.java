package com.unity3d.player;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Application;
import android.app.Fragment;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.ServiceConnection;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.IBinder;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.util.Log;
import android.util.TypedValue;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.TextView;

import com.flatplay.demo.unity.Answer;
import com.flatplay.demo.unity.Careless;
import com.flatplay.demo.unity.Helper;
import com.flatplay.demo.unity.Panel;
import com.flatplay.demo.unity.Phoenix;
import com.flatplay.demo.unity.Setup;
import com.flatplay.demo.unity.Start;

import java.io.File;
import java.io.FileOutputStream;
import java.util.Arrays;
import java.util.Locale;

/** Our own stand-in for a Unity game's start screen: it checks what such games count on. */
public class UnityPlayerActivity extends Activity {
    private interface Check { boolean holds() throws Exception; }
    private int failed, held;
    private TextView words;

    private void check(String what, Check check) {
        String why = "";
        try {
            if (check.holds()) {
                held++;
                return;
            }
        } catch (Throwable e) {
            why = ": " + e;
            Log.w("FlatDemo", what, e);
        }
        failed++;
        Log.e("FlatDemo", "FAILED " + what + why);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        String name = "com.flatplay.demo.unity";
        PackageManager packages = getPackageManager();
        check("its own name", () -> getPackageName().equals(name) && getApplicationContext().getPackageName().equals(name));
        check("its own application", () -> getApplication() instanceof Start && getApplicationContext() == getApplication());
        check("its start-up in order", () -> Start.ORDER.equals(Arrays.asList("attached as " + name, "provider of Start", "created")));
        check("what its first screen sent", () -> getIntent().getStringExtra("from") != null
                && getIntent().getComponent().equals(new ComponentName(name, UnityPlayerActivity.class.getName())));
        check("the way to its other screens", () -> packages.resolveActivity(new Intent(this, Answer.class), 0) != null
                && packages.getLaunchIntentForPackage(name).getComponent().getShortClassName().equals(".Splash"));
        check("a headset's maker", () -> Build.MANUFACTURER.toLowerCase(Locale.ENGLISH).contains("oculus"));
        check("an application", () -> getApplicationContext() instanceof Application);
        check("its version", () -> packages.getPackageInfo(name, 0).versionCode == 7);
        check("its notes", () -> "seven".equals(packages.getApplicationInfo(name, PackageManager.GET_META_DATA).metaData.getString("demo.word")));
        check("its screen's notes", () -> packages.getActivityInfo(getComponentName(), PackageManager.GET_META_DATA).metaData.getBoolean("unityplayer.UnityActivity"));
        check("no claim to be installed by a store", () -> packages.getInstallerPackageName(name) == null);
        check("its APK", () -> new File(getPackageCodePath()).canRead() && getPackageCodePath().equals(getApplicationInfo().sourceDir));
        check("its libraries", () -> new File(getApplicationInfo().nativeLibraryDir, "libphonegame.so").canRead());
        String[] parts = getApplicationInfo().splitSourceDirs;
        if (parts != null) {  // demo-parts.apks: a store cut it up (tools/build.sh)
            check("its two parts and no other phone's", () -> parts.length == 2 && !Arrays.toString(parts).contains("mips"));
            check("big data in one of them", () -> {
                try (java.io.InputStream in = getAssets().open("bin/Data/level")) {
                    byte[] all = new byte[64];
                    return new String(all, 0, in.read(all), "UTF-8").equals("from a part");
                }
            });
        }
        check("its words", () -> getString(getResources().getIdentifier("word", "string", getPackageName())).equals("from the game"));
        check("its theme", () -> {
            TypedValue value = new TypedValue();
            return getTheme().resolveAttribute(android.R.attr.windowBackground, value, true) && value.data == 0xff20c060;
        });
        check("its layouts", () -> {
            int layout = getResources().getIdentifier("words", "layout", getPackageName());
            words = (TextView) getLayoutInflater().inflate(layout, null);
            return words.getText().toString().equals("from the game");
        });
        check("layouts made for the application", () -> {
            int layout = getResources().getIdentifier("words", "layout", getPackageName());
            TextView other = (TextView) LayoutInflater.from(getApplicationContext()).inflate(layout, null);
            return other.getText().toString().equals("from the game");
        });
        // For the test of an update of the app around it.
        Log.i("FlatDemo", "saved before: " + getSharedPreferences(name + ".v2.playerprefs", 0).getInt("n", 0) + " "
                + new File(getFilesDir(), "saved").length() + " " + new File(getExternalFilesDir(null), "saved").length());
        check("folders to save in", () -> {
            for (File folder : new File[] {getFilesDir(), getCacheDir(), getExternalFilesDir(null), getExternalCacheDir(), getObbDir()}) {
                File file = new File(folder, "saved");
                try (FileOutputStream out = new FileOutputStream(file)) { out.write(7); }
                if (file.length() != 1) return false;
            }
            return true;
        });
        Log.i("FlatDemo", "data files: " + Arrays.toString(getObbDir().list((folder, file) -> file.endsWith(".obb"))));
        check("settings to save", () -> getSharedPreferences(name + ".v2.playerprefs", 0).edit().putInt("n", 7).commit()
                && getApplicationContext().getSharedPreferences(name + ".v2.playerprefs", 0).getInt("n", 0) == 7);
        check("all files, as its app may", () -> Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager());
        check("messages from others", () -> {
            BroadcastReceiver receiver = new BroadcastReceiver() { @Override public void onReceive(Context c, Intent i) {} };
            registerReceiver(receiver, new IntentFilter("com.flatplay.demo.SOMETHING"));
            unregisterReceiver(receiver);
            registerReceiver(new BroadcastReceiver() { @Override public void onReceive(Context c, Intent i) { heard = true; } },
                    new IntentFilter("com.flatplay.demo.ITSELF"), name + ".OWN", null);
            sendBroadcast(new Intent("com.flatplay.demo.ITSELF").setPackage(getPackageName()));
            return true;
        });
        check("files, asked the old way", () -> checkSelfPermission("android.permission.WRITE_EXTERNAL_STORAGE") == PackageManager.PERMISSION_GRANTED
                && packages.checkPermission("android.permission.READ_EXTERNAL_STORAGE", name) == PackageManager.PERMISSION_GRANTED);
        check("an intent for later", () -> PendingIntent.getActivity(this, 1, new Intent(this, UnityPlayerActivity.class), PendingIntent.FLAG_IMMUTABLE) != null);
        check("notifications", () -> {
            getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel("n", "n", NotificationManager.IMPORTANCE_LOW));
            return true;
        });
        check("sound", () -> getSystemService(AudioManager.class).requestAudioFocus(new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build()).build()) != AudioManager.AUDIOFOCUS_REQUEST_FAILED);
        check("shaking", () -> {
            getSystemService(Vibrator.class).vibrate(VibrationEffect.createOneShot(20, 100));
            return true;
        });
        check("settings for everybody to read", () -> getSharedPreferences("old", 1) != null);
        check("a link from headset to headset", () -> {
            android.net.ConnectivityManager net = getSystemService(android.net.ConnectivityManager.class);
            android.net.ConnectivityManager.NetworkCallback back = new android.net.ConnectivityManager.NetworkCallback();
            net.requestNetwork(new android.net.NetworkRequest.Builder().build(), back);
            net.unregisterNetworkCallback(back);
            return true;
        });
        // An emulator's ARM layer does not show Android's own half of Java to the app (imports.cpp).
        boolean sees = Build.SUPPORTED_ABIS[0].startsWith("arm") || System.getProperty("os.arch", "").startsWith("x86");
        if (sees) check("its files by the place on a headset", () -> {
            File there = new File("/sdcard/Android/data/" + name + "/files/saved");
            try (java.io.FileInputStream in = new java.io.FileInputStream(there); java.io.RandomAccessFile again = new java.io.RandomAccessFile(there, "rw")) {
                return there.exists() && there.length() == 1 && in.read() == 7 && again.read() == 7
                        && Arrays.asList(new File("/storage/emulated/0/Android/data/" + name + "/files").list()).contains("saved");
            }
        });
        // Firebase, which many games have, writes a part of itself into a file and loads that, twice in this order.
        if (sees || Build.VERSION.SDK_INT < 34) check("code that it writes itself", () -> {
            File code = new File(getCacheDir(), "resources_lib.jar");
            for (int i = 0; i < 2; i++) {
                if (i == 1 && !code.canWrite()) return false;  // some ask first
                try (FileOutputStream out = new FileOutputStream(code); java.io.FileInputStream in = new java.io.FileInputStream(getPackageCodePath())) {
                    byte[] block = new byte[1 << 16];
                    for (int n = in.read(block); n > 0; n = in.read(block)) out.write(block, 0, n);
                }
                Class<?> loaded = new dalvik.system.DexClassLoader(code.getPath(), getCacheDir().getPath(), null, ClassLoader.getSystemClassLoader().getParent()).loadClass(Answer.class.getName());
                if (loaded == Answer.class || !loaded.getName().equals(Answer.class.getName())) return false;
            }
            return true;
        });
        check("what a mod changes", () -> {
            System.loadLibrary("word");
            Log.i("FlatDemo", "its word: " + Start.word() + ", its number: " + Start.number());
            return true;
        });
        check("the headset's own library", () -> {
            System.loadLibrary("nsdk");
            return sound() == -1;
        });
        check("several screens at once", () -> {
            startActivities(new Intent[] {new Intent(this, Answer.class)});
            return startActivityIfNeeded(new Intent(this, Answer.class), 78);
        });
        check("work with a process of its own", () -> {
            new File(getFilesDir(), "setup").delete();
            return startForegroundService(new Intent(this, Setup.class)) != null;
        });
        check("a helper that Android turns away", () -> startForegroundService(new Intent(this, Careless.class)) != null
                && bindService(new Intent(this, Careless.class), nobody, BIND_AUTO_CREATE));
        read = packages.hasSystemFeature(PackageManager.FEATURE_WEBVIEW) ? null : "no web pages here";
        if (read == null) check("a web page", () -> {
            web = new android.webkit.WebView(this);
            web.getSettings().setJavaScriptEnabled(true);
            web.setWebViewClient(new android.webkit.WebViewClient() {
                @Override public void onPageFinished(android.webkit.WebView view, String page) { view.evaluateJavascript("document.title + navigator.userAgent.length", got -> read = got); }
            });
            web.loadDataWithBaseURL("https://demo.example/", "<title>a page</title>", "text/html", "utf-8", null);
            return true;
        });
        check("all methods of what it is given, as Unity's C# asks for them", () -> {
            for (Object one : new Object[] {packages, getBaseContext(), getApplicationContext(), getSystemService(android.app.job.JobScheduler.class), getPackageManager(), this})
                for (Class<?> type = one.getClass(); type != null; type = type.getSuperclass())
                    if (type.getDeclaredMethods().length + type.getDeclaredFields().length + type.getDeclaredConstructors().length == 0) return false;
            return true;
        });
        check("a loader of its classes", () -> getClassLoader().loadClass("com.unity3d.player.UnityPlayerActivity") == UnityPlayerActivity.class);
        check("a dialog", () -> {
            new AlertDialog.Builder(this).setMessage("a question").setPositiveButton("yes", null).show().dismiss();
            return true;
        });
        check("a service", () -> startService(new Intent(this, Helper.class).putExtra("n", 3)) != null
                && bindService(new Intent(this, Helper.class), line, BIND_AUTO_CREATE));
        startActivityForResult(new Intent(this, Answer.class).putExtra("question", 6), 77);
        setContentView(words != null ? words : new View(this));
        check("a permission question", () -> {
            getFragmentManager().beginTransaction().add(0, new Asks()).commit();
            return true;
        });
    }

    /** Unity asks from a fragment, and afterwards whether it may explain itself. */
    public static final class Asks extends Fragment {
        @Override public void onCreate(Bundle state) {
            super.onCreate(state);
            if (state == null) requestPermissions(new String[] {"android.permission.RECORD_AUDIO"}, 15);
        }
        @Override public void onRequestPermissionsResult(int request, String[] names, int[] results) {
            UnityPlayerActivity game = (UnityPlayerActivity) getActivity();
            game.check("whether to explain", () -> names.length == 1 && (game.shouldShowRequestPermissionRationale(names[0]) || true));
            game.done(results.length == 1 && results[0] == PackageManager.PERMISSION_GRANTED);
        }
    }

    private final ServiceConnection line = new ServiceConnection() {
        @Override public void onServiceConnected(ComponentName service, IBinder binder) {
            helper = service.getClassName() + ": " + ((Helper.Line) binder).word();
            unbindService(this);
        }
        @Override public void onServiceDisconnected(ComponentName service) {}
    };
    /** The helper that was turned away is not half there: whoever asks for it hears so. */
    private final ServiceConnection nobody = new ServiceConnection() {
        @Override public void onServiceConnected(ComponentName service, IBinder binder) {}
        @Override public void onServiceDisconnected(ComponentName service) {}
        @Override public void onNullBinding(ComponentName service) {
            alone = true;
            unbindService(this);
        }
    };
    private boolean alone;
    private String helper;
    private int answer;
    private boolean heard;
    @Override protected void onActivityResult(int request, int result, Intent data) {
        if (request == 77 && data != null) answer = data.getIntExtra("answer", 0);
    }

    private static native int sound();  // demo/nsdk.cpp
    private android.webkit.WebView web;
    private String read;

    private boolean away, back;
    /** To its flat screen through a headset's Home, and back (Panel). */
    private void visit() {
        away = true;
        PendingIntent panel = PendingIntent.getActivity(this, 0, new Intent(Intent.ACTION_MAIN).setClass(this, Panel.class), PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        startActivity(new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME).putExtra("extra_launch_in_home_pending_intent", panel));
    }
    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        back |= intent.getBooleanExtra("back", false);
    }

    private int waits;
    private void done(boolean microphone) {
        if (!away) visit();
        // Android delivers these when it has time, which just after its start can take a while.
        if (!(heard && Helper.stopped && answer == 7 && back && Setup.done(this) && alone && read != null) && ++waits < 160) {
            new android.os.Handler(android.os.Looper.getMainLooper()).postDelayed(() -> done(microphone), 250);
            return;
        }
        check("its flat screen, and the way back to VR", () -> back);
        check("the work with a process of its own, which ends that", () -> Setup.done(this));
        check("the helper that was turned away", () -> Careless.tried && alone);
        check("a web page, which says " + read, () -> read != null && (read.equals("no web pages here") || read.matches("\"a page[1-9]\\d*\"")));
        check("its service at work, which says " + helper, () -> "com.flatplay.demo.unity.Helper: from the game, 3, true".equals(helper));
        check("its service stopped by itself", () -> Helper.stopped);
        check("a message to itself", () -> heard);
        check("another screen's answer", () -> answer == 7);
        String told = held + " checks held, " + failed + " failed, microphone " + (microphone ? "allowed" : "refused");
        Log.i("FlatDemo", told);
        if (words != null) words.setText(told);
        String command = getIntent().getStringExtra("command");
        if (command != null) {
            Log.i("FlatDemo", "started anew with " + command);
            // Long after its set-up closed the player quits the game: by an end of the process, as many do, without closing a screen.
            if (Start.told().equals("setup-quit")) getWindow().getDecorView().postDelayed(() -> {
                Log.i("FlatDemo", "the player quits");
                System.exit(0);
            }, 7000);
            // Or it stops with an error while the set-up is only just gone. Android ends the process then, as games do that go on in another.
            if (Start.told().equals("setup-crash")) getWindow().getDecorView().postDelayed(() -> { throw new IllegalStateException("on purpose"); }, 1500);
        }
        else if (Start.told().equals("restart")) {
            java.util.ArrayList<Intent> all = new java.util.ArrayList<>();
            all.add(packages().getLaunchIntentForPackage(getPackageName()).putExtra("command", "a word for the next time"));
            startActivity(new Intent(this, Phoenix.class).putParcelableArrayListExtra("phoenix_restart_intents", all).putExtra("phoenix_main_process_pid", android.os.Process.myPid()));
        }
    }

    private PackageManager packages() { return getPackageManager(); }
    @Override public void onConfigurationChanged(Configuration c) { super.onConfigurationChanged(c); }
    @Override public void onBackPressed() { Log.i("FlatDemo", "asked to go back"); }
}
