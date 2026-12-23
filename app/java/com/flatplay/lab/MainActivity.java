package com.flatplay.lab;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Intent;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Process;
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
import java.util.List;

/** The test app's one screen: add a game, open it, and see how far it got. */
public final class MainActivity extends Activity {
    private LinearLayout list;
    private TextView message;
    private String news = "";

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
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
        show("");
        orders(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        orders(intent);
    }

    // For the tests: --es add <file, or demo> and --es open <package>.
    private void orders(Intent intent) {
        String file = intent.getStringExtra("add"), open = intent.getStringExtra("open");
        if (file != null) add(() -> file.equals("demo") ? getAssets().open("demo.apk") : new FileInputStream(file), open != null);
        else if (open != null) open(Game.read(new File(Game.all(getDataDir()), open)));
    }

    @Override
    protected void onResume() {
        super.onResume();
        show(news);
    }

    private void show(String told) {
        news = told;
        list.removeAllViews();
        text("FlatPlay (test)", 26, true);
        text("Opens a Quest game inside this app. Nothing is changed or installed.", 15, false);
        button("Add a game file", v -> startActivityForResult(
                new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), 1));
        button("Add the demo", v -> add(() -> getAssets().open("demo.apk"), false));
        message = text(news, 16, false);
        File[] homes = Game.all(getDataDir()).listFiles();
        if (homes != null) for (File home : homes) {
            Game game = home.getName().startsWith(".") ? null : Game.read(home);
            if (game == null) continue;
            text(game.label, 20, true);
            text(game.name + (game.prepared ? " (copy from the older app)" : ""), 13, false);
            button("Play", v -> open(game));
            button("Remove", v -> {
                stopGame();
                Importer.delete(game.home);
                show(game.label + " is removed.");
            });
        }
        String report = Report.read(getDataDir()), ended = lastEnd();
        if (!report.isEmpty()) {
            text("Last game", 20, true);
            TextView lines = text(report + ended, 12, false);
            lines.setTypeface(Typeface.MONOSPACE);
            lines.setTextIsSelectable(true);
        }
    }

    // Android notes how each of an app's processes ended.
    private String lastEnd() {
        if (Build.VERSION.SDK_INT < 30) return "";
        for (ApplicationExitInfo end : getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 8))
            if (end.getProcessName().endsWith(Game.PROCESS))
                return "ended: reason " + end.getReason() + ", status " + end.getStatus()
                        + (end.getDescription() == null ? "" : ", " + end.getDescription()) + "\n";
        return "";
    }

    private interface Source { InputStream open() throws IOException; }

    private void add(Source source, boolean thenOpen) {
        show("Adding the game...");
        new Thread(() -> {
            String result;
            Game added = null;
            try (InputStream in = source.open()) {
                added = Importer.add(this, in);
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
            runOnUiThread(() -> {
                show(told);
                if (game != null && thenOpen) open(game);
            });
        }, "add").start();
    }

    private void open(Game game) {
        if (game == null) {
            Log.w("FlatPlay", "no such game");
            return;
        }
        // Each game gets a process of its own, made for it.
        stopGame();
        try {
            Game.select(getDataDir(), game);
        } catch (IOException e) {
            show("The game could not be opened: " + e.getMessage());
            return;
        }
        startActivity(new Intent(this, GameActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
    }

    private void stopGame() {
        List<ActivityManager.RunningAppProcessInfo> running = getSystemService(ActivityManager.class).getRunningAppProcesses();
        if (running != null) for (ActivityManager.RunningAppProcessInfo p : running)
            if (p.processName.endsWith(Game.PROCESS)) Process.killProcess(p.pid);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        Uri file = data == null ? null : data.getData();
        if (request == 1 && result == RESULT_OK && file != null)
            add(() -> {
                InputStream in = getContentResolver().openInputStream(file);
                if (in == null) throw new IOException("the file cannot be opened");
                return in;
            }, false);
    }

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
