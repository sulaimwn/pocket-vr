package com.flatplay.lab;

import android.Manifest;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetFileDescriptor;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.text.format.DateUtils;
import android.util.Log;
import android.view.WindowInsets;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/** The library: the player's games, adding one, playing, and what went wrong. */
public final class MainActivity extends Activity {
    private static final int PICK = 1, MICROPHONE = 2;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    // One thing at a time, also when Android makes this screen anew meanwhile.
    private static boolean busy;
    private static String doing = "", news = "";
    private static MainActivity shown;
    private static final Map<String, Bitmap> PICTURES = new ConcurrentHashMap<>();

    private LibraryView view;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        shown = this;
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        view = new LibraryView(this, content);
        ScrollView all = new ScrollView(this);
        all.addView(content);
        all.setFillViewport(true);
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
        show();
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
        show();
        // A game that was just quit takes a moment to end.
        MAIN.postDelayed(redraw, 2000);
    }

    @Override
    public void onConfigurationChanged(Configuration now) {
        super.onConfigurationChanged(now);
        show();  // as many tiles in a row as fit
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

    private final Runnable redraw = () -> { if (!busy) show(); };

    // For the tests: --es add <file, or demo> and --es open <package>. They come by another
    // name of this screen, which only the test build has and only a computer over adb may use.
    private void orders(Intent intent) {
        if (intent.getComponent() == null || !intent.getComponent().getClassName().equals("com.flatplay.lab.Orders")) return;
        String file = intent.getStringExtra("add"), open = intent.getStringExtra("open");
        if (file != null) add(() -> file.equals("demo") ? getAssets().open("demo.apk") : new FileInputStream(file), 0, open != null);
        else if (open != null && !open.contains("/") && !open.startsWith(".")) open(Game.read(new File(Game.all(getDataDir()), open)), false);
    }

    // --- The screen --------------------------------------------------------------------
    private void show() {
        view.clear();
        Runnable add = this::pick, demo = () -> add(() -> getAssets().open("demo.apk"), 0, false);
        view.header(busy ? null : add);
        if (busy) {
            view.working(doing);
            return;
        }
        if (!news.isEmpty()) view.note(news, true, "OK", (Runnable) () -> {
            news = "";
            show();
        });
        String trouble = Trouble.of(this);
        if (trouble != null) view.note(trouble, true, "Send the report", (Runnable) this::send, "Details", (Runnable) this::details, "Close", (Runnable) () -> {
            Trouble.dismiss(this);
            show();
        });
        List<Game> games = games();
        if (games.isEmpty()) view.empty(add, demo);
        else {
            Game selected = Game.selected(getDataDir());
            String running = selected != null && Running.now(getDataDir()) != 0 ? selected.name : null;
            if (running != null) view.note(selected.label + " is still running.", false, "Continue", (Runnable) this::resume,
                    "Start again", (Runnable) () -> open(selected, true));
            view.games(games, PICTURES, running, new LibraryView.Tiles() {
                @Override public void open(Game game) {
                    if (game.name.equals(running)) resume();
                    else MainActivity.this.open(game, true);
                }
                @Override public void more(Game game) { MainActivity.this.more(game); }
            });
            load(games);
        }
        view.footer(this::about);
    }

    private List<Game> games() {
        List<Game> games = new ArrayList<>();
        File[] homes = Game.all(getDataDir()).listFiles();
        if (homes != null) for (File home : homes) {
            Game game = home.getName().startsWith(".") ? null : Game.read(home);
            if (game != null) games.add(game);
        }
        // The one played or added last comes first.
        games.sort(Comparator.comparingLong((Game g) -> -g.used()).thenComparing(g -> g.label, String.CASE_INSENSITIVE_ORDER));
        return games;
    }

    private void load(List<Game> games) {
        List<Game> without = new ArrayList<>();
        for (Game game : games) if (!PICTURES.containsKey(game.name) && LOOKED.add(game.name)) without.add(game);
        if (without.isEmpty()) return;
        new Thread(() -> {
            for (Game game : without) {
                Bitmap picture = Icons.of(getApplicationContext(), game);
                if (picture != null) PICTURES.put(game.name, picture);
            }
            MAIN.post(() -> { if (shown != null && !busy) shown.show(); });
        }, "pictures").start();
    }
    private static final Set<String> LOOKED = ConcurrentHashMap.newKeySet();

    private void more(Game game) {
        StringBuilder about = new StringBuilder(game.name).append("\n").append(game.size() >> 20).append(" MB on this phone");
        if (game.played() != 0) about.append("\nLast played ").append(DateUtils.getRelativeTimeSpanString(game.played()));
        if (game.prepared) about.append("\nA copy made by the older app");
        if (game.starter != null) about.append("\n\nIt has start-up code of its own that FlatPlay doesn't run yet, so it may not open.");
        new AlertDialog.Builder(this).setTitle(game.label).setMessage(about).setPositiveButton("Play", (dialog, which) -> open(game, true))
                .setNeutralButton("Remove", (dialog, which) -> new AlertDialog.Builder(this).setTitle("Remove " + game.label + "?")
                        .setMessage("Its copy in FlatPlay and everything it saved here are deleted. Your own file stays.")
                        .setPositiveButton("Remove", (d, w) -> remove(game)).setNegativeButton("Keep", null).show())
                .setNegativeButton("Close", null).show();
    }

    private void about() {
        AlertDialog.Builder dialog = new AlertDialog.Builder(this).setTitle(FullReport.version(this))
                .setMessage("FlatPlay opens Quest games you already have inside this app and shows them on the phone's screen. "
                        + "It comes with no games, changes none, and downloads none. Games run with what this app is allowed to do, no more.\n\n"
                        + "It is not made by or connected to Meta.")
                .setPositiveButton("Close", null);
        if (!Report.read(getDataDir()).isEmpty()) dialog.setNeutralButton("Last game", (d, which) -> details());
        dialog.show();
    }

    /** What the last game did, step by step. */
    private void details() {
        ApplicationExitInfo end = Build.VERSION.SDK_INT >= 30 ? FullReport.end(this) : null;
        TextView lines = new TextView(this);
        lines.setText(Report.read(getDataDir()) + (end == null ? "" : "ended: " + FullReport.words(end))
                + "\n\nThe report holds this app's and the game's own messages, and nothing else from your phone.");
        lines.setTextSize(12);
        lines.setTypeface(Typeface.MONOSPACE);
        lines.setTextIsSelectable(true);
        lines.setPadding(dp(24), dp(12), dp(24), 0);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(lines);
        new AlertDialog.Builder(this).setTitle("Last game").setView(scroll).setPositiveButton("Send the report", (d, which) -> send())
                .setNegativeButton("Close", null).show();
    }

    // The screen may be a new one by the time some work is done.
    private static void tell(String told) {
        news = told;
        if (shown != null) shown.show();
    }

    private void work(String what) {
        busy = true;
        news = "";
        doing = what;
        show();
    }

    private void pick() {
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), PICK);
    }

    // --- Adding ------------------------------------------------------------------------
    private interface Source { InputStream open() throws IOException; }

    private void add(Source source, long size, boolean thenOpen) {
        if (busy) return;
        work("Adding the game...");
        MainActivity app = this;
        new Thread(() -> {
            String result;
            Game added = null;
            try (InputStream in = source.open()) {
                added = Importer.add(app.getApplicationContext(), in, bytes -> MAIN.post(() -> {
                    if (busy && shown != null) shown.view.progress("Adding the game... " + (bytes >> 20)
                            + (size > 0 ? " of " + (size >> 20) : "") + " MB", (int) (bytes >> 20), (int) (size >> 20));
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
                if (game != null) {
                    PICTURES.remove(game.name);  // it may be a newer copy with a new picture
                    LOOKED.remove(game.name);
                    Toast.makeText(app.getApplicationContext(), told, Toast.LENGTH_SHORT).show();
                }
                tell(game == null ? told : "");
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
        work("Removing " + game.label + "...");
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
                PICTURES.remove(game.name);
                LOOKED.remove(game.name);
                tell("");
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
        work("Opening " + game.label + "...");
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

    private void resume() { startActivity(new Intent(this, GameActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)); }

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

    /** Ends the game's process and waits until it is gone. Not on the main thread. */
    private void stopGame() {
        int noted = Running.process(getDataDir()), listed = listed();
        if (noted == 0 && listed == 0) return;
        if (noted != 0) Process.killProcess(noted);
        if (listed != 0 && listed != noted) Process.killProcess(listed);
        // Its name goes first, its last ties to Android go last: wait for both to be gone.
        for (int i = 0; i < 100 && (listed() != 0 || Running.process(getDataDir()) != 0); i++) SystemClock.sleep(50);
    }

    private int listed() {
        List<ActivityManager.RunningAppProcessInfo> running = getSystemService(ActivityManager.class).getRunningAppProcesses();
        if (running != null) for (ActivityManager.RunningAppProcessInfo p : running) if (p.processName.endsWith(Game.PROCESS)) return p.pid;
        return 0;
    }

    // --- The report --------------------------------------------------------------------
    private void send() {
        if (busy) return;
        work("Writing the report...");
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
}
