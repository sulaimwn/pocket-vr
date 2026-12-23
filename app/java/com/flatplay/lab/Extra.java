package com.flatplay.lab;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Environment;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The file a big game keeps its data in beside its APK (OBB). Its name says whose
 * it is: main.<version>.<package>.obb, or patch. Most games find it in the folder
 * GameContext gives them for these. Unreal's look in places of their own choice,
 * of which this app may use one: obb/<package> in the phone's storage, with access
 * to all files.
 */
final class Extra {
    // Unreal's may be more than two. A phone's browser writes (1) into the name of a second download.
    private static final Pattern NAME = Pattern.compile("((?:main|patch|overflow\\d+)\\.(\\d+)\\.([\\w.]+?))(?: ?\\(\\d+\\))?\\.obb");
    // Other files that belong there, in an archive with the folders as they are on a headset.
    private static final Pattern PLACE = Pattern.compile("(?:.*/)?obb/([\\w.]+)/([^/]+)");

    final String name, game;
    private final long version;  // 0 when its name does not say

    private Extra(String name, String game, long version) {
        this.name = name;
        this.game = game;
        this.version = version;
    }

    /** Null for the name of any other file. */
    static Extra of(String name) {
        if (name == null) return null;
        Matcher m = NAME.matcher(name.substring(name.lastIndexOf('/') + 1)), place = PLACE.matcher(name);
        if (m.matches()) return new Extra(m.group(1) + ".obb", m.group(3), Long.parseLong(m.group(2)));
        return place.matches() ? new Extra(place.group(2), place.group(1), 0) : null;
    }

    /** Where a game's are; null while the phone's storage is away. */
    static File folder(Context context, String game) {
        File outside = context.getExternalFilesDir(null);
        return outside == null ? null : new File(outside, "games/" + game + "/obb");
    }

    private static File unreals(String game) { return new File(Environment.getExternalStorageDirectory(), "obb/" + game); }

    /** Before Android 11 this is an ordinary permission. */
    static boolean mayUseAllFiles(Context context) {
        return Build.VERSION.SDK_INT >= 30 ? Environment.isExternalStorageManager()
                : context.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private static final String HALF = ".part";  // of a file that is still being copied
    private static File[] files(File folder) {
        File[] files = folder == null ? null : folder.listFiles((dir, name) -> !name.endsWith(HALF));
        return files == null ? new File[0] : files;
    }

    /** The main one of the version that is here: a game looks for no other. */
    static boolean has(Context context, Game game) {
        String main = "main." + version(context, game) + "." + game.name + ".obb";
        return new File(folder(context, game.name), main).exists() || game.isUnreal() && new File(unreals(game.name), main).exists();
    }

    private static long version(Context context, Game game) {
        PackageInfo info = context.getPackageManager().getPackageArchiveInfo(game.apk().getPath(), 0);
        return info == null ? 0 : info.getLongVersionCode();
    }

    // What an older version of the game left, and copies that were cut short.
    private static void tidy(File folder, long version) {
        File[] files = folder.listFiles();
        if (files != null && version != 0) for (File file : files) {
            Extra extra = of(file.getName());
            if (file.getName().endsWith(HALF) || extra != null && extra.version != 0 && extra.version != version) file.delete();
        }
    }

    /** Puts an Unreal game's where it looks, as soon as this app may. Not on the main thread. */
    static void settle(Context context, Game game) throws IOException {
        if (!game.isUnreal() || !mayUseAllFiles(context)) return;
        for (File file : files(folder(context, game.name))) {
            File to = new File(unreals(game.name), file.getName());
            if (!to.getParentFile().isDirectory() && !to.getParentFile().mkdirs()) throw new IOException("the phone's storage cannot be used");
            to.delete();
            if (file.renameTo(to)) continue;
            try (FileInputStream in = new FileInputStream(file); FileOutputStream out = new FileOutputStream(to)) {
                Importer.copy(in, out, null);
            }
            file.delete();
        }
    }

    /** The files go with their game. */
    static void remove(String game) {
        for (File file : files(unreals(game))) file.delete();
        unreals(game).delete();  // only when nothing is left in it
    }

    /** Returns the game it was for. */
    Game add(Context context, InputStream source, Importer.Progress progress) throws IOException, Importer.Refused {
        Game to = Game.read(new File(Game.all(context.getDataDir()), game));
        if (to == null) throw new Importer.Refused("This data file belongs to a game that is not here yet (" + game + "). Add the game's APK first, then this file.");
        File folder = folder(context, game);
        if (folder == null || !folder.isDirectory() && !folder.mkdirs()) throw new IOException("the phone's storage cannot be used");
        File part = new File(folder, name + HALF);
        try (FileOutputStream out = new FileOutputStream(part)) {
            Importer.copy(source, out, progress);
            Game.sync(out);
        } catch (IOException e) {
            part.delete();
            throw e;
        }
        if (!part.renameTo(new File(folder, name))) throw new IOException("the data file cannot be stored");
        long wanted = version(context, to);
        if (version == wanted) {
            tidy(folder, wanted);
            if (to.isUnreal() && mayUseAllFiles(context)) tidy(unreals(game), wanted);
        }
        return to;
    }

    /** Games look for the file of their own version. Null when this is it. */
    String mismatch(Context context, Game to) {
        long wanted = version(context, to);
        return wanted == 0 || version == 0 || wanted == version ? null : "The data file is from version " + version + " of " + to.label
                + ", and your APK is version " + wanted + ". The game may not find it.";
    }
}
