package com.flatplay.lab;

import android.Manifest;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetFileDescriptor;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.util.Log;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.List;

/** The test app's one screen: add a game, open it, and see how far it got. */
public final class MainActivity extends Activity {
    private static final int PICK = 1, MICROPHONE = 2;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    // One thing at a time, also when Android makes this screen anew meanwhile.
    private static boolean busy;
    private static String news = "";
    private static MainActivity shown;

    private LinearLayout list;
    private TextView message;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        shown = this;
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        ScrollView all = new ScrollView(this);
        all.addView(list);
        int edge = dp(20);
        all.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                view.setPadding(bars.left + edge, bars.top + edge, bars.right + edge, bars.bottom + edge);
            } else view.setPadding(edge, edge, edge, edge);
            return insets;
        });
        all.setPadding(edge, edge, edge, edge);
        setContentView(all);
        Importer.recover(this);
        show(news);
        if (state == null) orders(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        orders(intent);
    }

    @Override
    protected void onResume() {
        super.onResume();
        show(news);
        // A game that was just quit takes a moment to end.
        MAIN.postDelayed(redraw, 2000);
    }

    @Override
    protected void onPause() {
        MAIN.removeCallbacks(redraw);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (shown == this) shown = null;
        super.onDestroy();
    }

    private final Runnable redraw = () -> { if (!busy) show(news); };

    // For the tests: --es add <file, or demo> and --es open <package>. They come by another
    // name of this screen, which only the test build has and only a computer over adb may use.
    private void orders(Intent intent) {
        if (intent.getComponent() == null || !intent.getComponent().getClassName().equals("com.flatplay.lab.Orders")) return;
        String file = intent.getStringExtra("add"), open = intent.getStringExtra("open");
        if (file != null) add(() -> file.equals("demo") ? getAssets().open("demo.apk") : new FileInputStream(file), 0, open != null);
        else if (open != null && !open.contains("/") && !open.startsWith(".")) open(Game.read(new File(Game.all(getDataDir()), open)), false);
    }

    // --- The screen --------------------------------------------------------------------
    private void show(String told) {
        news = told;
        list.removeAllViews();
        text("FlatPlay (test)", 26, true);
        text("Opens a Quest game inside this app. Nothing is changed or installed.", 15, false);
        if (!busy) {
            button("Add a game file", v -> startActivityForResult(
                    new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), PICK));
            button("Add the demo", v -> add(() -> getAssets().open("demo.apk"), 0, false));
        }
        message = text(news, 16, false);
        if (busy) return;
        Game selected = Game.selected(getDataDir());
        ActivityManager.AppTask playing = playing();
        File[] homes = Game.all(getDataDir()).listFiles();
        if (homes != null) for (File home : homes) {
            Game game = home.getName().startsWith(".") ? null : Game.read(home);
            if (game == null) continue;
            text(game.label, 20, true);
            text(game.name + (game.prepared ? " (copy from the older app)" : ""), 13, false);
            if (game.starter != null) text("It has start-up code of its own that FlatPlay does not run yet, so it may not open.", 13, false);
            boolean on = playing != null && selected != null && selected.name.equals(game.name);
            if (on) button("Continue", v -> playing.moveToFront());
            button(on ? "Start again" : "Play", v -> open(game, true));
            button("Remove", v -> new AlertDialog.Builder(this).setTitle("Remove " + game.label + "?")
                    .setMessage("Its copy in FlatPlay and everything it saved here are deleted. Your own file stays.")
                    .setPositiveButton("Remove", (dialog, which) -> remove(game)).setNegativeButton("Keep", null).show());
        }
        String report = Report.read(getDataDir());
        if (!report.isEmpty()) {
            text("Last game", 20, true);
            button("Send the report", v -> send());
            text("It holds this app's and the game's own messages, and nothing else from your phone.", 13, false);
            ApplicationExitInfo end = Build.VERSION.SDK_INT >= 30 ? FullReport.end(this) : null;
            TextView lines = text(report + (end == null ? "" : "ended: " + FullReport.words(end)), 12, false);
            lines.setTypeface(Typeface.MONOSPACE);
            lines.setTextIsSelectable(true);
        }
    }

    // The screen may be a new one by the time some work is done.
    private static void tell(String told) {
        if (shown != null) shown.show(told);
        else news = told;
    }

    // --- Adding ------------------------------------------------------------------------
    private interface Source { InputStream open() throws IOException; }

    private void add(Source source, long size, boolean thenOpen) {
        if (busy) return;
        busy = true;
        show("Adding the game...");
        MainActivity app = this;
        new Thread(() -> {
            String result;
            Game added = null;
            try (InputStream in = source.open()) {
                added = Importer.add(app.getApplicationContext(), in, bytes -> MAIN.post(() -> {
                    if (busy && shown != null) shown.message.setText("Adding the game... " + (bytes >> 20)
                            + (size > 0 ? " of " + (size >> 20) : "") + " MB");
                }), app::stopGame);
                result = added.label + " is ready.";
            } catch (Importer.Refused e) {
                result = e.getMessage();
            } catch (IOException | RuntimeException e) {
                Log.w("FlatPlay", "adding a game", e);
                result = "The game could not be added: " + e.getMessage();
            }
            Log.i("FlatPlay", "add: " + result);
            final String told = result;
            final Game game = added;
            MAIN.post(() -> {
                busy = false;
                tell(told);
                if (game != null && thenOpen && shown != null) shown.open(game, false);
            });
        }, "add").start();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        Uri file = data == null ? null : data.getData();
        if (request != PICK || result != RESULT_OK || file == null) return;
        long size = 0;
        try (AssetFileDescriptor about = getContentResolver().openAssetFileDescriptor(file, "r")) {
            if (about != null) size = about.getLength();
        } catch (IOException | RuntimeException unknown) {
            // Then without a total.
        }
        add(() -> {
            InputStream in = getContentResolver().openInputStream(file);
            if (in == null) throw new IOException("the file cannot be opened");
            return in;
        }, size, false);
    }

    private void remove(Game game) {
        if (busy) return;
        busy = true;
        show("Removing " + game.label + "...");
        new Thread(() -> {
            Game selected = Game.selected(getDataDir());
            if (selected != null && selected.name.equals(game.name)) stopGame();
            Importer.delete(game.home);
            File outside = getExternalFilesDir(null);
            if (outside != null) Importer.delete(new File(outside, "games/" + game.name));
            String[] kept = new File(getDataDir(), "shared_prefs").list();
            if (kept != null) for (String file : kept)
                if (file.startsWith(game.name + "+") && file.endsWith(".xml"))
                    deleteSharedPreferences(file.substring(0, file.length() - 4));
            MAIN.post(() -> {
                busy = false;
                tell(game.label + " is removed.");
            });
        }, "remove").start();
    }

    // --- Playing -----------------------------------------------------------------------
    private void open(Game game, boolean ask) {
        if (busy) return;
        if (game == null) {
            Log.w("FlatPlay", "no such game");
            return;
        }
        busy = true;
        show("Opening " + game.label + "...");
        new Thread(() -> {
            // Each game gets a process of its own, made for it. Sent while the last one
            // is still being ended, the new start would end with it.
            stopGame();
            String wrong = "";
            try {
                Game.select(getDataDir(), game);
            } catch (IOException e) {
                wrong = "The game could not be opened: " + e.getMessage();
            }
            final String told = wrong;
            boolean microphone = ask && wantsMicrophone(game);
            MAIN.post(() -> {
                busy = false;
                tell(told);
                if (!told.isEmpty() || shown == null) return;
                // Asked for here, not in the middle of the game, which would stop for it.
                if (microphone) shown.requestPermissions(new String[] {Manifest.permission.RECORD_AUDIO}, MICROPHONE);
                else shown.start();
            });
        }, "open").start();
    }

    private void start() {
        startActivity(new Intent(this, GameActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == MICROPHONE) start();  // without it the game has no voice chat
    }

    private boolean wantsMicrophone(Game game) {
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) return false;
        PackageInfo about = getPackageManager().getPackageArchiveInfo(game.apk().getPath(), PackageManager.GET_PERMISSIONS);
        return about != null && about.requestedPermissions != null
                && Arrays.asList(about.requestedPermissions).contains(Manifest.permission.RECORD_AUDIO);
    }

    private ActivityManager.AppTask playing() {
        if (Running.now(getDataDir()) == 0) return null;
        for (ActivityManager.AppTask task : getSystemService(ActivityManager.class).getAppTasks()) {
            ComponentName screen;
            try {
                screen = task.getTaskInfo().baseIntent.getComponent();
            } catch (IllegalArgumentException gone) {
                continue;
            }
            // By its name in the manifest: a leaving game takes its task away with it.
            if (screen != null && screen.getClassName().equals("com.flatplay.lab.GameActivity")) return task;
        }
        return null;
    }

    /** Ends the game's process and waits until it is gone. Not on the main thread. */
    private void stopGame() {
        int noted = Running.now(getDataDir()), listed = listed();
        if (noted == 0 && listed == 0) return;
        if (noted != 0) Process.killProcess(noted);
        if (listed != 0 && listed != noted) Process.killProcess(listed);
        // Its name goes first, its last ties to Android go last: wait for both to be gone.
        for (int i = 0; i < 100 && (listed() != 0 || noted != 0 && new File("/proc/" + noted).exists()); i++) SystemClock.sleep(50);
    }

    private int listed() {
        List<ActivityManager.RunningAppProcessInfo> running = getSystemService(ActivityManager.class).getRunningAppProcesses();
        if (running != null) for (ActivityManager.RunningAppProcessInfo p : running) if (p.processName.endsWith(Game.PROCESS)) return p.pid;
        return 0;
    }

    // --- The report --------------------------------------------------------------------
    private void send() {
        if (busy) return;
        busy = true;
        show("Writing the report...");
        new Thread(() -> {
            String wrong = "";
            try {
                FullReport.write(this);
            } catch (IOException e) {
                wrong = "The report could not be written: " + e.getMessage();
            }
            final String told = wrong;
            MAIN.post(() -> {
                busy = false;
                tell(told);
                if (!told.isEmpty() || shown == null) return;
                Intent intent = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_STREAM, ReportProvider.REPORT)
                        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                intent.setClipData(ClipData.newRawUri("", ReportProvider.REPORT));
                shown.startActivity(Intent.createChooser(intent, "Send the report"));
            });
        }, "report").start();
    }

    // --- Small things ------------------------------------------------------------------
    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private TextView text(String s, int size, boolean bold) {
        TextView view = new TextView(this);
        view.setText(s);
        view.setTextSize(size);
        if (bold) view.setTypeface(Typeface.DEFAULT_BOLD);
        view.setPadding(0, dp(6), 0, dp(4));
        list.addView(view);
        return view;
    }

    private void button(String s, View.OnClickListener action) {
        Button view = new Button(this);
        view.setText(s);
        view.setAllCaps(false);
        view.setOnClickListener(action);
        list.addView(view);
    }
}
