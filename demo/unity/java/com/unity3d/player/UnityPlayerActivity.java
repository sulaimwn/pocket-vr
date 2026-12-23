package com.unity3d.player;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Application;
import android.app.Fragment;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.util.Log;
import android.util.TypedValue;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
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
        check("a headset's maker", () -> Build.MANUFACTURER.toLowerCase(Locale.ENGLISH).contains("oculus"));
        check("an application", () -> getApplicationContext() instanceof Application);
        check("its version", () -> packages.getPackageInfo(name, 0).versionCode == 7);
        check("its notes", () -> "seven".equals(packages.getApplicationInfo(name, PackageManager.GET_META_DATA).metaData.getString("demo.word")));
        check("its screen's notes", () -> packages.getActivityInfo(getComponentName(), PackageManager.GET_META_DATA).metaData.getBoolean("unityplayer.UnityActivity"));
        check("no claim to be installed by a store", () -> packages.getInstallerPackageName(name) == null);
        check("its APK", () -> new File(getPackageCodePath()).canRead() && getPackageCodePath().equals(getApplicationInfo().sourceDir));
        check("its libraries", () -> new File(getApplicationInfo().nativeLibraryDir, "libphonegame.so").canRead());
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
        check("folders to save in", () -> {
            for (File folder : new File[] {getFilesDir(), getCacheDir(), getExternalFilesDir(null), getExternalCacheDir(), getObbDir()}) {
                File file = new File(folder, "saved");
                try (FileOutputStream out = new FileOutputStream(file)) { out.write(7); }
                if (file.length() != 1) return false;
            }
            return true;
        });
        check("settings to save", () -> getSharedPreferences(name + ".v2.playerprefs", 0).edit().putInt("n", 7).commit()
                && getApplicationContext().getSharedPreferences(name + ".v2.playerprefs", 0).getInt("n", 0) == 7);
        check("all files, as its app may", () -> Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager());
        check("messages from others", () -> {
            BroadcastReceiver receiver = new BroadcastReceiver() { @Override public void onReceive(Context c, Intent i) {} };
            registerReceiver(receiver, new IntentFilter("com.flatplay.demo.SOMETHING"));
            unregisterReceiver(receiver);
            return true;
        });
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
        check("a loader of its classes", () -> getClassLoader().loadClass("com.unity3d.player.UnityPlayerActivity") == UnityPlayerActivity.class);
        check("a dialog", () -> {
            new AlertDialog.Builder(this).setMessage("a question").setPositiveButton("yes", null).show().dismiss();
            return true;
        });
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

    private void done(boolean microphone) {
        String told = held + " checks held, " + failed + " failed, microphone " + (microphone ? "allowed" : "refused");
        Log.i("FlatDemo", told);
        if (words != null) words.setText(told);
    }

    @Override public void onConfigurationChanged(Configuration c) { super.onConfigurationChanged(c); }
}
