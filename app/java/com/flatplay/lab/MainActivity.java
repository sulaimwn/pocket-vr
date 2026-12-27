package com.flatplay.lab;

import android.Manifest;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.text.format.DateUtils;
import android.util.Log;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/** The library: the player's games, adding one, playing, and what went wrong. */
public final class MainActivity extends Activity {
    private static final int PICK = 1, ANSWER = 2, DATA = 3, FOLDER = 4;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    // One thing at a time, also when Android makes this screen anew meanwhile.
    private static boolean busy;
    private static String doing = "", news = "";
    private static MainActivity shown;
    private static final Map<String, Bitmap> PICTURES = new ConcurrentHashMap<>();

    private LibraryView view;

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putString("dataFor", dataFor);  // Android may end this app while its own screen for files is open
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        shown = this;
        if (Build.VERSION.SDK_INT >= 31) getSplashScreen().setSplashScreenTheme(getResources().getIdentifier("Start", "style", getPackageName()));  // for the games, too
        if (state != null && dataFor == null) dataFor = state.getString("dataFor");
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
        if (Importer.recover(this) && news.isEmpty()) news = "The last file was not added to its end, because Android closed Pocket VR meanwhile. Add it again.";
        show();
        if (state == null) orders(getIntent());
        anew(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        orders(intent);
        anew(intent);
    }

    // A game that starts itself anew, with what it hands to its next start (GameContext).
    static final String ANEW = "com.flatplay.lab.anew";
    /** The screen of the game's that its new process begins with, when it is not the first one, how that was called, and the place of the one
     *  that called: if it stays, the player comes back to it. */
    static final String SCREEN = "com.flatplay.lab.screen", CALL = "com.flatplay.lab.call", BEHIND = "com.flatplay.lab.behind";
    private static Bundle handed;
    private static String place;
    private static volatile String behind;
    private static Intent call;
    private void anew(Intent intent) {
        Bundle own;
        String type, back;
        Intent how;
        try {
            if (!intent.hasExtra(ANEW)) return;
            own = intent.getBundleExtra(ANEW);
            type = intent.getStringExtra(SCREEN);
            how = intent.getParcelableExtra(CALL);
            back = intent.getStringExtra(BEHIND);
        } catch (RuntimeException foreign) {
            return;  // anybody may call this screen, with things in it that this app does not know: until Android 12 one question unpacks them all
        }
        if (!Running.isAnew(getDataDir())) return;
        Game game = Game.selected(getDataDir());
        if (game == null || busy) return;
        long now = SystemClock.elapsedRealtime();
        ANEWS.removeIf(then -> now - then > 60_000);
        ANEWS.add(now);
        if (ANEWS.size() > 3) {
            tell(game.label + " starts itself anew again and again.");
            return;
        }
        handed = own;
        place = type == null ? null : Parts.placeOfScreen(game, type);
        behind = back == null || Parts.screenAt(game, back) == null ? null : back;
        call = how;
        open(game, false, true);
    }
    private static final List<Long> ANEWS = new ArrayList<>();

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
        MAIN.removeCallbacks(look);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (shown == this) shown = null;
        super.onDestroy();
    }

    private final Runnable redraw = () -> { if (!busy) show(); };
    // While it says that a game is still running, that may end.
    private final Runnable look = new Runnable() {
        @Override public void run() {
            if (Running.now(getDataDir()) == 0) redraw.run();
            else MAIN.postDelayed(this, 2000);
        }
    };

    // For the tests: --es add <file, or demo>, --es open <package>, --es controls <profile>, and --es wake <anything> for a process that Android
    // begins by itself. They come by
    // another name of this screen, which a store build leaves out and only a computer over adb may use.
    private String ordered;  // the profile for the game that is opened next
    private void orders(Intent intent) {
        if (intent.getComponent() == null || !intent.getComponent().getClassName().equals("com.flatplay.lab.Orders")) return;
        String file = intent.getStringExtra("add"), open = intent.getStringExtra("open");
        ordered = intent.getStringExtra("controls");
        if (intent.hasExtra("wake")) startService(new Intent().setClassName(this, Parts.SERVICE + 0));
        if (file != null) {
            List<Item> items = new ArrayList<>();
            for (String one : file.split(",")) items.add(new Item(() -> one.equals("demo") ? getAssets().open("demo.apk") : new FileInputStream(one), one, 0));
            add(items, open != null);
        }
        else if (open != null && !open.contains("/") && !open.startsWith(".")) open(Game.read(new File(Game.all(getDataDir()), open)), false);
    }

    // --- The screen --------------------------------------------------------------------
    private void show() {
        // A phone that goes to sleep stops copying, and big games take their time.
        if (busy) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        view.clear();
        Runnable add = this::pick, demo = () -> add(new ArrayList<>(Arrays.asList(new Item(() -> getAssets().open("demo.apk"), "demo.apk", 0))), false);
        view.header(busy ? null : add, () -> startActivity(new Intent(this, SettingsActivity.class)));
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
            MAIN.removeCallbacks(look);
            if (running != null) MAIN.postDelayed(look, 2000);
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
        List<Game> games = Game.every(getDataDir());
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
        Ui ui = new Ui(this);
        LinearLayout page = ui.column();
        page.setPadding(dp(24), dp(12), dp(24), 0);
        page.addView(ui.words(about.toString(), 14, Ui.QUIET, false));
        Profile controls = Profiles.of(getDataDir(), game);
        Game selected = Game.selected(getDataDir());
        boolean runs = selected != null && selected.name.equals(game.name) && Running.now(getDataDir()) != 0;
        AlertDialog[] asked = new AlertDialog[1];
        page.addView(ui.line("Controls", controls.face + "  " + controls.name, () -> {
            asked[0].dismiss();
            SettingsActivity.choose(this, game, () -> more(game));
        }), ui.below(14));
        int sees = Arrays.asList(HEADSETS).indexOf(game.headset());
        if (!game.prepared && !game.isFlat()) page.addView(ui.line("Headset", HEADSET_NAMES[Math.max(0, sees)], () -> {
            asked[0].dismiss();
            headset(game, Math.max(0, sees));
        }), ui.below(8));
        asked[0] = new AlertDialog.Builder(this).setTitle(game.label).setView(page).setPositiveButton(runs ? "Continue" : "Play", (dialog, which) -> {
                    if (runs) resume();
                    else open(game, true);
                })
                .setNeutralButton("Data files", (dialog, which) -> data(game))
                .setNegativeButton("Remove", (dialog, which) -> new AlertDialog.Builder(this).setTitle("Remove " + game.label + "?")
                        .setMessage("Its copy in Pocket VR and everything it saved here are deleted. Your own file stays.")
                        .setPositiveButton("Remove", (d, w) -> remove(game)).setNegativeButton("Keep", null).show()).show();
    }

    private static final Integer[] HEADSETS = {0, 2, 3};
    private static final String[] HEADSET_NAMES = {"By itself", "Quest 2", "Quest 3"};
    private void headset(Game game, int now) {
        String[] names = {HEADSET_NAMES[0] + ": as the game says", HEADSET_NAMES[1] + ": every game for a Quest knows it", HEADSET_NAMES[2] + ": for games that turn a Quest 2 away"};
        new AlertDialog.Builder(this).setTitle("Headset that " + game.label + " sees").setSingleChoiceItems(names, now, (dialog, which) -> {
            try {
                game.setHeadset(HEADSETS[which]);
            } catch (IOException e) {
                tell("That could not be saved: " + e.getMessage());
            }
            dialog.dismiss();
            more(game);
        }).setNegativeButton("Cancel", null).show();
    }

    private static String dataFor;  // the game whose data files are being picked
    private void data(Game game) {
        dataFor = game.name;
        new AlertDialog.Builder(this).setTitle("Data files for " + game.label)
                .setMessage("Big games keep their data in files beside the APK, often one that ends in .obb. Pick those files, or the folder they are in. Pocket VR makes a copy; yours stay as they are.")
                .setPositiveButton("Pick files", (dialog, which) -> pick(DATA))
                .setNeutralButton("Pick a folder", (dialog, which) -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), FOLDER))
                .setNegativeButton("Cancel", null).show();
    }

    private void about() {
        AlertDialog.Builder dialog = new AlertDialog.Builder(this).setTitle(FullReport.version(this))
                .setMessage("Pocket VR opens Quest games you already have inside this app and shows them on the phone's screen. "
                        + "It comes with no games, changes none, and downloads none. Games run with what this app is allowed to do, no more.\n\n"
                        + "It is not made by or connected to Meta.")
                .setPositiveButton("Close", null).setNegativeButton("Licences", (d, which) -> licences());
        if (!Report.read(getDataDir()).isEmpty()) dialog.setNeutralButton("Last game", (d, which) -> details());
        dialog.show();
    }

    /** What the last game did, step by step. */
    private void details() {
        ApplicationExitInfo end = Build.VERSION.SDK_INT >= 30 ? FullReport.end(this) : null;
        read("Last game", Report.read(getDataDir()) + (end == null ? "" : "ended: " + FullReport.words(end))
                + "\n\nThe report holds your phone's model, what Pocket VR and the games you opened wrote to the log, and Android's crash notes, which can hold bits of the game's memory. Send it only to people you trust.")
                .setPositiveButton("Send the report", (d, which) -> send()).setNegativeButton("Close", null).show();
    }

    private void licences() {
        String text;
        try (InputStream in = getAssets().open("licences.txt")) {
            ByteArrayOutputStream all = new ByteArrayOutputStream();
            Importer.copy(in, all, null);
            text = all.toString();
        } catch (IOException none) {
            text = "GPL-3.0";
        }
        read("Licences", text).setPositiveButton("Close", null).show();
    }

    private AlertDialog.Builder read(String title, String text) {
        TextView lines = new TextView(this);
        lines.setText(text);
        lines.setTextSize(12);
        lines.setTypeface(Typeface.MONOSPACE);
        lines.setTextIsSelectable(true);
        lines.setPadding(dp(24), dp(12), dp(24), 0);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(lines);
        return new AlertDialog.Builder(this).setTitle(title).setView(scroll);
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

    private void pick() { pick(PICK); }
    private void pick(int request) {
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), request);
    }

    // --- Adding ------------------------------------------------------------------------
    private interface Source { InputStream open() throws IOException; }

    /** A file to add: a game, a game's data file, or an archive of these. */
    private static final class Item {
        final Source source;
        final String name;
        final long size;
        final Extra extra;  // null unless it is known as a game's data
        final Game home;    // the game that it was picked for, or null

        Item(Source source, String name, long size) { this(source, name, size, Extra.picked(name), null); }
        Item(Source source, String name, long size, Extra extra, Game home) {
            this.source = source;
            this.name = name;
            this.size = size;
            this.extra = extra;
            this.home = home;
        }

        private boolean ends(String... endings) {
            for (String one : endings) if (name != null && name.toLowerCase(Locale.ROOT).endsWith(one)) return true;
            return false;
        }

        /** The same file as this game's data, whatever its name: some file apps give a whole path for it, or none. */
        Item of(Game game, boolean alone, Context context) {
            if (ends(".apk")) return this;  // a game after all
            Extra known = alone ? Extra.main(context, name, game) : null;
            if (known == null && name != null) known = Extra.of(name, game);
            if (known == null && name != null) known = Extra.of(name.substring(name.lastIndexOf('/') + 1), game);
            return new Item(source, name, size, known != null ? known : Extra.of("data", game), game);
        }

        /** What is in it may be the game's data, and not it itself. */
        boolean isArchive() { return home != null && ends(".zip", ".xapk", ".apks", ".apkm"); }

        /** Neither a game nor an archive of games, which begin with these two letters. */
        boolean isStrange() throws IOException, Importer.Refused {
            if (extra != null) return false;
            if (name != null && name.toLowerCase(Locale.ROOT).endsWith(".obb")) return true;
            byte[] head = new byte[6];
            try (InputStream in = source.open()) {
                for (int at = 0, n; at < head.length && (n = in.read(head, at, head.length - at)) > 0; ) at += n;
            }
            String known = Archives.strange(head);
            if (known != null) throw new Importer.Refused(known);
            return head[0] != 'P' || head[1] != 'K';
        }
    }

    private void add(List<Item> items, boolean thenOpen) {
        if (busy || items.isEmpty()) return;
        // The games' own files come first: an archive among them may hold data for one, and other data goes to its game, too.
        items.sort(Comparator.comparing(item -> item.extra != null ? 2 : item.ends(".apk") ? 0 : 1));
        work("Adding the game...");
        MainActivity app = this;
        new Thread(() -> {
            StringBuilder troubles = new StringBuilder();
            List<Item> strange = new ArrayList<>();
            Game added = null;
            try (Importer.Batch batch = new Importer.Batch(app.getApplicationContext(), app::stopGame)) {
                for (int i = 0; i < items.size(); i++) {
                    Item item = items.get(i);
                    Extra extra = item.extra;
                    try {
                        if (item.isStrange()) {
                            extra = item.name == null ? null : Extra.naming(app.getApplicationContext(), item.name);
                            if (extra == null && !item.ends(".apk")) {  // a damaged one is refused below, as a game
                                strange.add(item);
                                continue;
                            }
                        }
                    } catch (Importer.Refused e) {
                        Log.i("FlatPlay", "add: " + e.getMessage());
                        tellOnce(troubles, e.getMessage());
                        continue;
                    } catch (IOException | RuntimeException e) {
                        // It is told when the file is opened again.
                    }
                    final Extra data = extra;
                    String what = (data != null ? "Adding the game's data" : "Adding the game") + (items.size() > 1 ? " (" + (i + 1) + " of " + items.size() + ")" : "") + "... ";
                    Importer.Progress progress = bytes -> MAIN.post(() -> {
                        if (busy && shown != null) shown.view.progress(what + (bytes >> 20) + (item.size > 0 ? " of " + (item.size >> 20) : "") + " MB",
                                (int) (bytes >> 20), (int) (item.size >> 20));
                    });
                    Game whole = data != null ? join(batch, troubles) : null;  // its game may be among the parts that came before
                    if (whole != null) added = whole;
                    String result, trouble = null;
                    try (InputStream in = item.source.open()) {
                        Game game = item.isArchive() ? batch.add(in, progress, item.home, data) : data != null ? batch.add(data, in, progress) : batch.add(in, progress);
                        if (game != null) added = game;
                        result = game == null ? "one file of several is here." : game.ready();
                        if (data != null && game != null) trouble = data.mismatch(app.getApplicationContext(), game);
                    } catch (Importer.Refused e) {
                        trouble = result = e.getMessage();
                    } catch (IOException | RuntimeException e) {
                        Log.w("FlatPlay", "adding a game", e);
                        trouble = result = "The game could not be added: " + e.getMessage();
                        batch.lost(e.getMessage());  // it may not even have been opened
                    }
                    Log.i("FlatPlay", "add: " + result);
                    tellOnce(troubles, trouble);
                }
                Game whole = join(batch, troubles);
                if (whole != null) added = whole;
                for (String one : batch.refusals) tellOnce(troubles, one);
            }
            final Game game = added;
            MAIN.post(() -> {
                busy = false;
                if (game != null) {
                    PICTURES.clear();  // one may be a newer copy with a new picture
                    LOOKED.clear();
                    Toast.makeText(app.getApplicationContext(), game.label + " is ready.", Toast.LENGTH_SHORT).show();
                }
                tell(troubles.toString());
                if (!strange.isEmpty() && shown != null) shown.whose(strange);
                else if (game != null && thenOpen && shown != null) shown.open(game, false);
            });
        }, "add").start();
    }

    private static void tellOnce(StringBuilder troubles, String trouble) {
        if (trouble != null && troubles.indexOf(trouble) < 0) troubles.append(troubles.length() == 0 ? "" : "\n\n").append(trouble);
    }

    /** Makes one game of the files that belong together; null when none waited. */
    private static Game join(Importer.Batch batch, StringBuilder troubles) {
        if (!batch.waits()) return null;
        String result;
        Game game = null;
        try {
            game = batch.join();
            result = game == null ? "nothing waited." : game.ready();
        } catch (Importer.Refused e) {
            tellOnce(troubles, result = e.getMessage());
        } catch (IOException | RuntimeException e) {
            Log.w("FlatPlay", "adding a game", e);
            tellOnce(troubles, result = "The game could not be added: " + e.getMessage());
        }
        Log.i("FlatPlay", "add: " + result);
        return game;
    }

    /** Some games' data files have names that say nothing about them. */
    private void whose(List<Item> files) {
        List<Game> games = games();
        String other = (files.size() == 1 && files.get(0).name != null ? files.get(0).name + " is" : "These files are") + " not a game that Android can read.";
        if (games.isEmpty()) {
            tell(other + " If it is a game's data, add the game's APK first.");
            return;
        }
        String[] names = new String[games.size()];
        for (int i = 0; i < names.length; i++) names[i] = games.get(i).label;
        new AlertDialog.Builder(this).setTitle(other + " Is it the data of one of these?").setItems(names, (dialog, which) -> {
            List<Item> known = new ArrayList<>();
            for (Item file : files) known.add(file.of(games.get(which), files.size() == 1, this));
            add(known, false);
        }).setNegativeButton("No", null).show();
    }

    /** Everything in a folder of data files, or in the one for this game somewhere inside it. */
    private void addFolder(Uri tree, String name) {
        Game game = Game.read(new File(Game.all(getDataDir()), name));
        if (busy || game == null) return;
        work("Looking at the folder...");
        new Thread(() -> {
            List<Item> files = new ArrayList<>();
            String wrong = "";
            try {
                look(tree, DocumentsContract.getTreeDocumentId(tree), "", game, files);
                boolean inside = false;
                for (Item file : files) inside |= Extra.within(file.name, game) != null;
                List<Item> own = new ArrayList<>();
                for (Item file : files) {
                    Extra extra = inside ? Extra.within(file.name, game) : Extra.of(file.name, game);
                    if (extra != null) own.add(new Item(file.source, file.name, file.size, extra, null));
                }
                files = own;
                if (files.isEmpty()) wrong = "There is nothing in that folder.";
            } catch (RuntimeException e) {
                Log.w("FlatPlay", "looking at a folder", e);
                wrong = "The folder could not be read: " + e.getMessage();
            }
            final List<Item> all = files;
            final String told = wrong;
            MAIN.post(() -> {
                busy = false;
                tell(told);
                if (told.isEmpty() && shown != null) shown.add(all, false);
            });
        }, "folder").start();
    }

    private void look(Uri tree, String folder, String path, Game game, List<Item> files) {
        try (Cursor all = getContentResolver().query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder), new String[] {DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.COLUMN_SIZE}, null, null, null)) {
            while (all != null && all.moveToNext()) {
                String id = all.getString(0), name = all.getString(1);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(all.getString(2))) look(tree, id, path + name + "/", game, files);
                else if (!name.toLowerCase(Locale.ROOT).endsWith(".apk")) {
                    Uri file = DocumentsContract.buildDocumentUriUsingTree(tree, id);
                    files.add(new Item(() -> stream(file), path + name, all.getLong(3), null, null));
                }
            }
        }
    }

    private InputStream stream(Uri file) throws IOException {
        InputStream in = getContentResolver().openInputStream(file);
        if (in == null) throw new IOException("the file cannot be opened");
        return in;
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == ANSWER) next();
        if (request != PICK && request != DATA && request != FOLDER || result != RESULT_OK || data == null) return;
        if (request == FOLDER) {
            if (dataFor != null) addFolder(data.getData(), dataFor);
            return;
        }
        Game known = request == DATA && dataFor != null ? Game.read(new File(Game.all(getDataDir()), dataFor)) : null;
        List<Item> items = new ArrayList<>();
        ClipData several = data.getClipData();
        if (several != null) for (int i = 0; i < several.getItemCount(); i++) items.add(item(several.getItemAt(i).getUri()));
        else if (data.getData() != null) items.add(item(data.getData()));
        if (known != null) {
            boolean alone = items.size() == 1;
            items.replaceAll(item -> item.of(known, alone, this));
        }
        add(items, false);
    }

    private Item item(Uri file) {
        String name = null;
        long size = 0;
        try {  // it may be read when this screen is gone, too
            getContentResolver().takePersistableUriPermission(file, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException once) {
            // Not every place offers that.
        }
        try (Cursor about = getContentResolver().query(file, new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}, null, null, null)) {
            if (about != null && about.moveToFirst()) {
                name = about.getString(0);
                size = about.getLong(1);
            }
        } catch (RuntimeException unknown) {
            // Then without a total.
        }
        return new Item(() -> stream(file), name, size);
    }

    private void remove(Game game) {
        if (busy) return;
        work("Removing " + game.label + "...");
        new Thread(() -> {
            stopGame(game.name);
            Importer.delete(game.home);
            Extra.remove(game.name);
            getSharedPreferences("asked", 0).edit().remove(game.name).apply();
            try {
                Profiles.choose(getDataDir(), game.name, null);
            } catch (IOException e) {
                Log.w("FlatPlay", "forgetting a game's controls", e);
            }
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
    private void open(Game game, boolean ask) { open(game, ask, false); }
    private void open(Game game, boolean ask, boolean anew) {
        if (busy) return;
        starts++;
        if (!anew) forget();
        if (game == null) {
            Log.w("FlatPlay", "no such game");
            return;
        }
        if (ordered != null) try {
            Profiles.choose(getDataDir(), game.name, ordered);
        } catch (IOException e) {
            Log.w("FlatPlay", "choosing controls", e);
        }
        ordered = null;
        work("Opening " + game.label + "...");
        new Thread(() -> {
            // Each game gets a process of its own, made for it. Sent while the last one
            // is still being ended, the new start would end with it.
            // One that starts itself anew may still write its last score on the way out.
            for (int i = 0; anew && i < 40 && Running.process(getDataDir()) != 0; i++) SystemClock.sleep(50);
            // A set-up that is done closes itself. A menu that opens its options stays, and the player comes back to it.
            if (behind != null && !Running.isLast(getApplicationContext(), behind)) behind = null;
            stopGame();
            String wrong = "";
            Game whole = game;
            try {
                if (!game.complete) whole = Importer.complete(getApplicationContext(), game);
                Children.prepare(whole);
                Game.select(getDataDir(), whole);
            } catch (Importer.Refused e) {
                wrong = e.getMessage();
            } catch (IOException | RuntimeException | LinkageError e) {
                Log.w("FlatPlay", "opening a game", e);
                wrong = "The game could not be opened: " + e.getMessage();
            }
            final String told = wrong;
            final Game ready = whole;
            // Asked for here, not in the middle of the game, which would stop for it.
            List<String> wanted = ask ? wanted(ready) : new ArrayList<>();
            MAIN.post(() -> {
                busy = false;
                tell(told);
                if (told.isEmpty() && shown != null) shown.ask(ready, wanted);
            });
        }, "open").start();
    }

    // Its data file may be in the wrong place until this app is allowed to use the right one.
    private void settle(Game game) {
        work("Opening " + game.label + "...");
        new Thread(() -> {
            String wrong = "";
            try {
                Extra.settle(getApplicationContext(), game);
            } catch (IOException e) {
                wrong = "The game's data file could not be put in its place: " + e.getMessage();
            }
            final String told = wrong;
            MAIN.post(() -> {
                busy = false;
                tell(told);
                if (told.isEmpty() && shown != null) shown.start();
            });
        }, "settle").start();
    }

    // Its first screen may be gone by now: whichever is there comes back.
    private void resume() {
        for (ActivityManager.AppTask task : Running.tasks(this)) try {
            task.moveToFront();
            return;
        } catch (IllegalArgumentException gone) {
            // It ended just now.
        }
        Running.ask(getDataDir());
        startActivity(new Intent(this, GameActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }

    private void start() {
        int own = Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK;
        Intent game = (call != null ? new Intent(call) : new Intent()).setClassName(this, place != null ? place : Parts.START);
        if (handed != null) game.putExtra(ANEW, handed);
        // Android makes the one behind only when the player comes back to it, in the same process or in a new one.
        Intent[] all = behind == null ? new Intent[] {game.addFlags(own)} : new Intent[] {new Intent().setClassName(this, behind).addFlags(own), game};
        forget();
        Running.ask(getDataDir());
        startActivities(all);
        watch(getApplicationContext(), ++starts, System.currentTimeMillis(), 15, 0);
    }
    private static int starts;  // whoever watches an earlier one stops
    /** What a game that starts itself anew has handed over: not for the next one. */
    private static void forget() {
        handed = null;
        place = behind = null;
        call = null;
    }

    /** A game whose process ends before Android has made a screen in it leaves an empty one, which stays. This screen is behind that. */
    private static void watch(Context app, int start, long since, int left, int gone) {
        MAIN.postDelayed(() -> {
            if (start != starts) return;
            File data = app.getDataDir();
            int last = Running.since(data) >= since ? Running.last(data) : 0;
            if (last != 0 && Running.process(data) == 0) {  // twice the same: some start themselves anew
                if (last == gone) {
                    Running.closeTasks(app);
                    if (shown != null) shown.redraw.run();  // it may have taken the game for running
                    return;
                }
            } else last = 0;
            if (left > 0) watch(app, start, since, left - 1, last);
        }, 1000);
    }

    // --- What a game needs and this app was not allowed yet --------------------------------
    private static Game waiting;  // for the answers
    private static List<String> questions = new ArrayList<>();

    private void ask(Game game, List<String> wanted) {
        waiting = game;
        questions = wanted;
        next();
    }

    /** The next question, then the game, whatever the answers were. */
    private void next() {
        if (waiting == null) return;
        if (questions.isEmpty()) {
            Game game = waiting;
            waiting = null;
            settle(game);
            return;
        }
        String question = questions.remove(0);
        if (question.equals(EXTRA)) {
            new AlertDialog.Builder(this).setTitle(waiting.label + " is missing its data file")
                    .setMessage("This game came as two files: its APK, and a big one whose name ends in .obb. Add that one too.")
                    .setPositiveButton("Choose the file", (dialog, which) -> {
                        dataFor = waiting.name;
                        waiting = null;
                        pick(DATA);
                    })
                    .setNeutralButton("Pick its folder", (dialog, which) -> {
                        dataFor = waiting.name;
                        waiting = null;
                        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), FOLDER);
                    })
                    .setNegativeButton("Start anyway", (dialog, which) -> next()).setCancelable(false).show();
            return;
        }
        if (!question.equals(FILES)) {  // the microphone, without which the game has no voice chat, or files before Android 11
            requestPermissions(question.equals(Manifest.permission.BLUETOOTH_CONNECT) ? new String[] {question, Manifest.permission.BLUETOOTH_SCAN} : new String[] {question}, ANSWER);
            return;
        }
        String name = waiting.label;
        new AlertDialog.Builder(this).setTitle("Files on your phone")
                .setMessage(name + " asks to use files on your phone. Some games keep their levels or saves there and stop without them; others do fine.\n\n"
                        + "To allow it, switch on \"All files access\" for Pocket VR on the next screen. It counts for every game you open in Pocket VR.")
                .setPositiveButton("Next", (dialog, which) -> {
                    try {
                        startActivityForResult(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.fromParts("package", getPackageName(), null)), ANSWER);
                    } catch (ActivityNotFoundException e) {
                        next();
                    }
                })
                .setNegativeButton("Not now", (dialog, which) -> {
                    if (waiting != null) getSharedPreferences("asked", 0).edit().putBoolean(waiting.name, false).apply();
                    next();
                }).setCancelable(false).show();
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == ANSWER) next();
    }

    /** Android itself remembers a no about its own permissions. */
    private List<String> wanted(Game game) {
        List<String> wanted = new ArrayList<>();
        if (game.wantsExtra && !Extra.has(this, game)) wanted.add(EXTRA);
        PackageInfo about = getPackageManager().getPackageArchiveInfo(game.apk().getPath(), PackageManager.GET_PERMISSIONS);
        if (about == null || about.requestedPermissions == null) return wanted;
        List<String> asks = Arrays.asList(about.requestedPermissions);
        if (asks.contains(Manifest.permission.RECORD_AUDIO) && checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED)
            wanted.add(Manifest.permission.RECORD_AUDIO);
        // Vests and straps that a game shakes. It would ask as soon as it starts, and stand still for the question. One that is older than
        // the question counts on it (voice chat looks for headphones).
        boolean speaks = asks.contains(Manifest.permission.BLUETOOTH_CONNECT) || asks.contains(Manifest.permission.BLUETOOTH) && about.applicationInfo.targetSdkVersion < 31;
        if (Build.VERSION.SDK_INT >= 31 && speaks && checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED)
            wanted.add(Manifest.permission.BLUETOOTH_CONNECT);
        // Players in one room who find each other without a network.
        if (Build.VERSION.SDK_INT >= 33 && asks.contains(Manifest.permission.NEARBY_WIFI_DEVICES) && checkSelfPermission(Manifest.permission.NEARBY_WIFI_DEVICES) != PackageManager.PERMISSION_GRANTED)
            wanted.add(Manifest.permission.NEARBY_WIFI_DEVICES);
        // Unity's games name the older permission whether or not they use it, and have a folder of their own: they are asked about when
        // a place that all apps share is written in their code. Unreal's get a folder.
        boolean files = asks.contains(FILES) || asks.contains(Manifest.permission.WRITE_EXTERNAL_STORAGE) && about.applicationInfo.targetSdkVersion < 30
                && !game.has("libunity.so") && !game.leadsUnreal()
                || game.shared && (asks.contains(Manifest.permission.READ_EXTERNAL_STORAGE) || asks.contains(Manifest.permission.WRITE_EXTERNAL_STORAGE));
        if (!canAskForFiles() || Extra.mayUseAllFiles(this)) return wanted;
        // Once the player said no to it, only when the game could not go on without.
        if (files && (getSharedPreferences("asked", 0).getBoolean(game.name, true) || Trouble.early(this, game)))
            wanted.add(Build.VERSION.SDK_INT >= 30 ? FILES : Manifest.permission.WRITE_EXTERNAL_STORAGE);
        return wanted;
    }

    private static final String FILES = "android.permission.MANAGE_EXTERNAL_STORAGE", EXTRA = "extra";
    private boolean canAskForFiles() {
        try {
            return Arrays.asList(getPackageManager().getPackageInfo(getPackageName(), PackageManager.GET_PERMISSIONS).requestedPermissions).contains(FILES);
        } catch (PackageManager.NameNotFoundException never) {
            return false;
        }
    }

    /** The same, when it is this one that runs. */
    private void stopGame(String name) {
        Game selected = Game.selected(getDataDir());
        if (selected != null && selected.name.equals(name)) stopGame();
    }
    /** Ends the game's process and waits until it is gone. Not on the main thread. */
    private void stopGame() {
        Running.stopServices(this);
        Running.stopHelper(this);
        int noted = Running.process(getDataDir()), listed = listed();
        if (noted == 0 && listed == 0) return;
        if (noted != 0) Process.killProcess(noted);
        if (listed != 0 && listed != noted) Process.killProcess(listed);
        // Its name goes first, its last ties to Android go last: wait for both to be gone.
        for (int i = 0; i < 100 && (listed() != 0 || Running.process(getDataDir()) != 0 || Running.listed(this, Game.HELPER) != 0); i++) SystemClock.sleep(50);
        Trouble.dismiss(this);  // that was us
    }

    private int listed() { return Running.listed(this, Game.PROCESS); }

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
