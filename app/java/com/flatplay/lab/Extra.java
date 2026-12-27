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
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The files a big game keeps its data in beside its APK. Most are called
 * main.<version>.<package>.obb, or patch, which says whose they are; some have
 * other names, or folders. Most games find them in the folder GameContext gives
 * them for these, or in the place on a headset that this stands for (paths.cpp).
 * Unreal's Java half looks in places of its own choice, of which this app may
 * use one: obb/<package> in the phone's storage, with access to all files.
 */
final class Extra {
    // Unreal's may be more than two. A phone's browser writes (1) into the name of a second download, and some sites a number.
    private static final Pattern NAME = Pattern.compile("(main|patch|overflow\\d+)\\.(?:(\\d+)\\.)?([a-z_][\\w.]*?)(?:-\\d{1,3})?(?: ?\\(\\d+\\))?\\.obb", Pattern.CASE_INSENSITIVE);
    private static final String PART = "(?:\\.part\\d+)";  // of a file in several pieces, after the game's name
    // Other files that belong there, in an archive with the folders as they are on a headset. No name may lead out of its folder.
    private static final String FILE = "((?:(?!\\.\\.?/)[^/]+/)*(?!\\.\\.?$)[^/]+)";
    private static final Pattern PLACE = Pattern.compile("(?:.*/)?obb/([\\w.]+)/" + FILE, Pattern.CASE_INSENSITIVE), INSIDE = Pattern.compile(FILE);
    private static final Pattern LOOSE = Pattern.compile("(?:.*/)?obb/[^/]+", Pattern.CASE_INSENSITIVE);
    // The game's other folder there, for what it saves or fetches: levels, songs, saves from a headset.
    private static final Pattern OWN = Pattern.compile("(?:.*?/)?data/([\\w.]+)/files/" + FILE, Pattern.CASE_INSENSITIVE);
    private static final Pattern NAMED = Pattern.compile("(?:.*/)?[a-z_]\\w*(?:\\.\\w+)+/.+", Pattern.CASE_INSENSITIVE);

    final String name, game;     // its place in the folder, and whose that is, both as the file has them
    private final String kind, version;  // main or another, and the digits after it; null when its name does not say
    private final boolean own;           // it goes to the other folder

    private Extra(String name, String game, String kind, String version) { this(name, game, kind, version, false); }
    private Extra(String name, String game, String kind, String version, boolean own) {
        this.name = name;
        this.game = game;
        this.kind = kind;
        this.version = version;
        this.own = own;
    }

    /** By its name alone, or its place in an archive; null for any other file. */
    static Extra of(String name) {
        if (name == null) return null;
        Matcher m = NAME.matcher(last(name)), place = PLACE.matcher(name), own = OWN.matcher(name);
        if (m.matches()) return new Extra(plain(name), m.group(3), m.group(1).toLowerCase(Locale.ROOT), m.group(2));
        if (own.matches() && !(place.matches() && place.start(1) < own.start(1))) return new Extra(own.group(2), own.group(1), null, null, true);
        return place.matches() ? new Extra(place.group(2), place.group(1), null, null) : null;
    }

    /** The same for a file that is picked: some file apps give its whole path for a name, which says nothing about whose it is. */
    static Extra picked(String name) {
        return name == null || name.toLowerCase(Locale.ROOT).endsWith(".apk") ? null : of(name);
    }

    /** Anything in such a folder. */
    static boolean isData(String name) { return PLACE.matcher(name).matches() || OWN.matcher(name).matches() || isLoose(name); }

    /** In a folder with a name like a game's, which may be one that is here. */
    static boolean isNamed(String name) { return NAMED.matcher(name).matches(); }

    /** In a folder for these, without one for the game. */
    static boolean isLoose(String name) { return LOOSE.matcher(name).matches(); }

    /** One that is known to be for this game. `place` may have folders; null when it is no such name. */
    static Extra of(String place, Game game) {
        Extra own = of(place);
        if (own != null && !(own.own && !own.game.equalsIgnoreCase(game.name))) return own;  // another app's folder says nothing
        if (isLoose(place)) place = plain(place);
        return INSIDE.matcher(place).matches() ? new Extra(place, game.name, null, null) : null;
    }

    /** One in a folder that is called like the game, wherever that is; null for any other. */
    static Extra within(String place, Game game) {
        Matcher own = OWN.matcher(place);
        if (own.matches() && own.group(1).equalsIgnoreCase(game.name)) return of(place);
        Matcher rest = Pattern.compile("(?:.*/)?" + Pattern.quote(game.name) + "/(.+)", Pattern.CASE_INSENSITIVE).matcher(place);
        return rest.matches() ? of(rest.group(1), game) : null;
    }

    /** One with a name of another kind that says its game all the same; null when it says none that is here. */
    static Extra naming(Context context, String name) {
        if (name.toLowerCase(Locale.ROOT).endsWith(".apk")) return null;  // a game whose download went wrong
        for (Game game : Game.every(context.getDataDir()))
            if (Pattern.compile("(?:^|\\W)" + Pattern.quote(game.name) + PART + "?(?:-\\d{1,3})?(?: ?\\(\\d+\\))?\\.\\w+$", Pattern.CASE_INSENSITIVE).matcher(name).find()) {
                Extra main = main(context, name, game);  // <package>.obb
                return main != null ? main : new Extra(plain(name), game.name, null, null);
            }
        return null;
    }

    /** The one file that was picked for a game without its main one: that is what it is meant to be, whatever a site called it. */
    static Extra main(Context context, String name, Game game) {
        String lower = name == null ? ".obb" : last(name).toLowerCase(Locale.ROOT);
        if (!lower.endsWith(".obb") || lower.startsWith("patch") || lower.startsWith("overflow") || of(name) != null || !game.wantsExtra || has(context, game)) return null;
        return new Extra("main", game.name, "main", Long.toString(version(context, game)));
    }

    private static String last(String name) { return name.substring(name.lastIndexOf('/') + 1); }
    private static String plain(String name) { return last(name).replaceFirst("(?i)(?:-\\d{1,3})?(?: ?\\(\\d+\\))?(\\.obb)$", "$1"); }
    private long number() {
        try {
            return version == null ? 0 : Long.parseLong(version);
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    /** Where a game's are; null while the phone's storage is away. */
    static File folder(Context context, String game) {
        File outside = context.getExternalFilesDir(null);
        return outside == null ? null : new File(outside, "games/" + game + "/obb");
    }

    private static File own(Context context, String game) {
        File outside = context.getExternalFilesDir(null);
        return outside == null ? null : new File(outside, "games/" + game + "/files");
    }

    private static File unreals(String game) { return new File(Environment.getExternalStorageDirectory(), "obb/" + game); }

    /** Before Android 11 this is an ordinary permission. */
    static boolean mayUseAllFiles(Context context) {
        return Build.VERSION.SDK_INT >= 30 ? Environment.isExternalStorageManager()
                : context.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    /** Whether an Unreal game's saves go to its own folder, and not to the one such games share in the phone's storage: where this
     *  app may not use that one, and once they are here. */
    static boolean ledUnreal(Context context, File outside) {
        if (!mayUseAllFiles(context)) return true;
        for (String engine : new String[] {"files/UE4Game", "files/UnrealGame"}) if (new File(outside, engine).exists()) return true;
        return false;
    }

    private static final String HALF = ".part";  // of a file that is still being copied
    private static File[] files(File folder) {
        File[] files = folder == null ? null : folder.listFiles(file -> file.isFile() && !file.getName().endsWith(HALF));
        return files == null ? new File[0] : files;
    }

    /** The main one of the version that is here: a game looks for no other. */
    static boolean has(Context context, Game game) {
        for (String main : new String[] {"main." + version(context, game) + "." + game.name + ".obb", "main." + game.name + ".obb"})
            if (new File(folder(context, game.name), main).exists() || game.isUnreal() && new File(unreals(game.name), main).exists()) return true;
        return false;
    }

    private static long version(Context context, Game game) {
        PackageInfo info = context.getPackageManager().getPackageArchiveInfo(game.apk().getPath(), 0);
        return info == null ? 0 : info.getLongVersionCode();
    }

    // What an older version of the game left of the same kind, and copies that were cut short.
    private void tidy(File folder) {
        File[] files = folder.listFiles();
        if (files != null) for (File file : files) {
            Extra other = of(file.getName());
            if (file.getName().endsWith(HALF) || other != null && kind.equals(other.kind) && other.number() != 0 && other.number() != number()) file.delete();
        }
    }

    /** Puts an Unreal game's where it looks, as soon as this app may. Not on the main thread. */
    static void settle(Context context, Game game) throws IOException {
        if (!game.isUnreal() || !mayUseAllFiles(context)) return;
        for (File file : files(folder(context, game.name))) {
            Extra extra = of(file.getName());
            if (extra == null || extra.kind == null) continue;  // the game asks for others by the place on a headset (paths.cpp)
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

    /** The files that settle() put there go with their game. Others there are the player's own. */
    static void remove(String game) {
        for (File file : files(unreals(game))) {
            Extra extra = of(file.getName());
            if (extra != null && extra.kind != null) file.delete();
        }
        unreals(game).delete();  // only when nothing is left in it
    }

    /** Copies that were cut short when Android ended this app, and whether there were any. Not while a game is being added. */
    static boolean clean(Context context) {
        boolean cut = false;
        for (Game game : Game.every(context.getDataDir())) {
            File folder = folder(context, game.name);
            File[] halves = folder == null ? null : folder.listFiles(file -> file.getName().endsWith(HALF));
            if (halves != null) for (File half : halves) cut |= half.delete();
        }
        return cut;
    }

    // The name may have other letters large or small than the game's, or go on after it (main.<package>.part0.obb).
    private Game target(Context context) {
        Game longer = null;
        for (Game one : Game.every(context.getDataDir())) {
            if (one.name.equalsIgnoreCase(game)) return one;
            if (kind != null && game.toLowerCase(Locale.ROOT).matches(Pattern.quote(one.name.toLowerCase(Locale.ROOT)) + PART)) longer = one;
        }
        return longer;
    }

    boolean isOwn() { return own; }
    /** Whether it may be meant for this game, or for another one that is here. */
    boolean isFor(Game one, File games) { return !own || game.equalsIgnoreCase(one.name) || new File(games, game).isDirectory(); }
    /** The game whose own folder it goes to; null for the other folder. */
    String whoseOwn(Context context) {
        Game to = own ? target(context) : null;
        return to == null ? null : to.name;
    }
    /** Whether the game has saved or fetched one of this name itself. */
    boolean isHere(Context context) {
        String whose = whoseOwn(context);
        return whose != null && new File(own(context, whose), name).isFile();
    }

    /** Returns the game it was for. */
    Game add(Context context, InputStream source, Importer.Progress progress) throws IOException, Importer.Refused {
        Game to = target(context);
        if (to == null) throw new Importer.Refused("This data file belongs to a game that is not here yet (" + game + "). Add the game's APK first, then this file.");
        File folder = own ? own(context, to.name) : folder(context, to.name);
        // Games look for exactly their own name.
        File file = new File(folder, kind == null || !to.name.equalsIgnoreCase(game) ? name : kind + "." + (version == null ? "" : version + ".") + to.name + ".obb");
        if (folder == null || !file.getParentFile().isDirectory() && !file.getParentFile().mkdirs()) throw new IOException("the phone's storage cannot be used");
        File halves = folder(context, to.name);  // where clean() finds them
        if (!halves.isDirectory() && !halves.mkdirs()) throw new IOException("the phone's storage cannot be used");
        File part = new File(halves, file.getName() + HALF);
        try (FileOutputStream out = new FileOutputStream(part)) {
            Importer.copy(source, out, progress);
            Game.sync(out);
        } catch (IOException e) {
            part.delete();
            throw e;
        }
        if (own && file.isFile()) {  // it may be a save
            File before = new File(file.getPath() + ".before");
            for (int i = 2; before.exists(); i++) before = new File(file.getPath() + ".before" + i);
            file.renameTo(before);
        }
        if (!part.renameTo(file)) throw new IOException("the data file cannot be stored");
        if (kind != null && number() != 0 && number() == version(context, to)) {
            tidy(folder);
            if (to.isUnreal() && mayUseAllFiles(context)) tidy(unreals(to.name));
        }
        return to;
    }

    /** Games look for the file of their own version. Null when this is it. */
    String mismatch(Context context, Game to) {
        long wanted = version(context, to);
        return wanted == 0 || number() == 0 || wanted == number() ? null : "The data file is from version " + version + " of " + to.label
                + ", and your APK is version " + wanted + ". The game may not find it.";
    }
}
