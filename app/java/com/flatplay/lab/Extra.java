package com.flatplay.lab;

import android.content.Context;
import android.content.pm.PackageInfo;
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
    private static final Pattern NAME = Pattern.compile("(?:main|patch)\\.(\\d+)\\.([\\w.]+)\\.obb");

    final String name, game;
    private final long version;

    private Extra(String name, String game, long version) {
        this.name = name;
        this.game = game;
        this.version = version;
    }

    /** Null for the name of any other file. */
    static Extra of(String name) {
        if (name == null) return null;
        Matcher m = NAME.matcher(name.substring(name.lastIndexOf('/') + 1));
        return m.find() ? new Extra(m.group(), m.group(2), Long.parseLong(m.group(1))) : null;
    }

    /** Where a game's are; null while the phone's storage is away. */
    static File folder(Context context, String game) {
        File outside = context.getExternalFilesDir(null);
        return outside == null ? null : new File(outside, "games/" + game + "/obb");
    }

    private static File unreals(String game) { return new File(Environment.getExternalStorageDirectory(), "obb/" + game); }

    static boolean mayUseAllFiles() { return Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager(); }

    private static File[] files(File folder) {
        File[] files = folder == null ? null : folder.listFiles((dir, name) -> of(name) != null && name.endsWith(".obb"));
        return files == null ? new File[0] : files;
    }

    static boolean has(Context context, Game game) {
        return files(folder(context, game.name)).length > 0 || game.isUnreal() && files(unreals(game.name)).length > 0;
    }

    /** Puts an Unreal game's where it looks, as soon as this app may. Not on the main thread. */
    static void settle(Context context, Game game) throws IOException {
        if (!game.isUnreal() || !mayUseAllFiles()) return;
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
        for (File file : files(unreals(game))) if (game.equals(of(file.getName()).game)) file.delete();
        unreals(game).delete();  // only when nothing is left in it
    }

    /** Returns the game it was for. */
    Game add(Context context, InputStream source, Importer.Progress progress) throws IOException, Importer.Refused {
        Game to = Game.read(new File(Game.all(context.getDataDir()), game));
        if (to == null) throw new Importer.Refused("This data file belongs to a game that is not here yet (" + game + "). Add the game's APK first, then this file.");
        File folder = folder(context, game);
        if (folder == null || !folder.isDirectory() && !folder.mkdirs()) throw new IOException("the phone's storage cannot be used");
        File part = new File(folder, name + ".part");
        try (FileOutputStream out = new FileOutputStream(part)) {
            Importer.copy(source, out, progress);
            Game.sync(out);
        } catch (IOException e) {
            part.delete();
            throw e;
        }
        if (!part.renameTo(new File(folder, name))) throw new IOException("the data file cannot be stored");
        return to;
    }

    /** Games look for the file of their own version. Null when this is it. */
    String mismatch(Context context, Game to) {
        PackageInfo info = context.getPackageManager().getPackageArchiveInfo(to.apk().getPath(), 0);
        return info == null || info.getLongVersionCode() == version ? null : "The data file is from version " + version + " of " + to.label
                + ", and your APK is version " + info.getLongVersionCode() + ". The game may not find it.";
    }
}
