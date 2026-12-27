package com.flatplay.lab;

import android.content.Context;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.ComponentInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.content.res.AssetManager;
import android.content.res.XmlResourceParser;
import android.os.Build;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;

import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.concurrent.locks.ReentrantLock;
import java.util.function.Consumer;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Copies a game file in, looks at it without running any of it, and unpacks its libraries. */
final class Importer {
    /** Why a game cannot be played, in words for the player. */
    static class Refused extends Exception {
        Refused(String why) { super(why); }
    }
    /** Nobody can tell what it was: perhaps one part of a game. */
    private static final class Damaged extends Refused { Damaged(String why) { super(why); } }

    private static final String NARROW = "lib/armeabi", ANDROID = "http://schemas.android.com/apk/res/android";

    private static final String INCOMING = ".incoming-", REPLACED = ".replaced-";
    private static final ReentrantLock BUSY = new ReentrantLock();

    // A build for an emulator's own processor, for tests, takes a game's libraries for that one.
    private static String wide(Context context) {
        return context.getApplicationInfo().nativeLibraryDir.endsWith("x86_64") ? "lib/x86_64/" : "lib/arm64-v8a/";
    }

    private Importer() {}

    /** The names in a folder, which are written apart from the files. */
    private static void sync(File folder) {
        try {
            FileDescriptor open = Os.open(folder.getPath(), OsConstants.O_RDONLY, 0);
            try {
                Os.fsync(open);
            } finally {
                Os.close(open);
            }
        } catch (ErrnoException ignored) {
            // It is written a little later.
        }
    }

    interface Progress { void at(long bytes); }

    /**
     * What is picked at once. A store cuts some games into several APKs: the base, and parts with what one phone needs of the
     * rest: its processor's libraries, pictures for its screen, big data. These wait here until all are copied, in whatever
     * order they come, and are put together then. Nobody tidies up meanwhile: half a copy looks like one that was cut short.
     */
    static final class Batch implements AutoCloseable {
        private final Context context;
        private final File games;
        private final Consumer<String> replacing;
        private final List<Piece> waiting = new ArrayList<>();
        private final Set<String> stopped = new HashSet<>();
        private String lost;
        /** One of the files did not come. Whose it was nobody knows: nothing is put together from the rest, and older copies stay. */
        void lost(String why) { if (lost == null) lost = why == null ? "it cannot be read" : why; }
        /** What else the player should hear, though a game was added. */
        final List<String> refusals = new ArrayList<>();

        /** `replacing` hears its package name before a game that is there already gives way to a copy, or gets a part. */
        Batch(Context context, Consumer<String> replacing) {
            this.context = context;
            this.replacing = replacing;
            games = Game.all(context.getDataDir());
            games.mkdirs();
            BUSY.lock();
            finish(games);
            // Android would read nothing of an archive in which one name begins with "/" or has "..". No file is written by such a name here.
            if (Build.VERSION.SDK_INT >= 34) dalvik.system.ZipPathValidator.clearCallback();
        }

        /** A game's file, or an archive with games and their data. Null for one that waits for the rest of its game. */
        Game add(InputStream source, Progress progress) throws IOException, Refused { return add(source, progress, null, null); }

        /** The same for an archive that is said to be `owner`'s data: what is in it, or else it `itself`, as some games read it. */
        Game add(InputStream source, Progress progress, Game owner, Extra itself) throws IOException, Refused {
            // A new name each time: Android remembers a file's contents by where it is,
            // and would answer with the last game added.
            File incoming = new File(games, INCOMING + System.nanoTime());
            if (!incoming.mkdirs()) throw new IOException("no room for the game");
            Piece piece = null;
            try {
                File apk = new File(incoming, "game.apk");
                try (FileOutputStream out = new FileOutputStream(apk)) {
                    copy(source, out, progress);
                    Game.sync(out);
                }
                List<String> inside = inside(apk, owner, games);
                if (!inside.isEmpty()) return addAll(apk, inside, progress, owner);
                if (owner != null) {
                    try (FileInputStream in = new FileInputStream(apk)) {
                        return itself.add(context, in, null);
                    }
                }
                piece = Piece.of(context, incoming, apk);
                if (piece != null) {
                    waiting.add(piece);
                    return null;
                }
                return store(context, games, incoming, replacing);
            } catch (IOException | Damaged e) {
                lost(e.getMessage());
                throw e;
            } finally {
                if (piece == null) delete(incoming);
            }
        }

        /** A data file on its own. */
        Game add(Extra data, InputStream source, Progress progress) throws IOException, Refused {
            String whose = data.whoseOwn(context);
            if (whose != null && stopped.add(whose)) replacing.accept(whose);  // a game that runs would write its older ones over them
            return data.add(context, source, progress);
        }

        private Game addAll(File archive, List<String> inside, Progress progress, Game owner) throws IOException, Refused {
            Game last = null, game = owner;
            List<Piece> outside = new ArrayList<>(waiting);
            List<Game> here = new ArrayList<>();
            Refused first = null;
            boolean joined = false, kept = false;
            try (ZipFile zip = new ZipFile(archive)) {
                for (String as : inside) {
                    String name = place(as);
                    boolean game_ = name.toLowerCase(Locale.ROOT).endsWith(".apk") && !Extra.isData(name);  // as inside() sorts them
                    try {
                        if (!game_ && !joined) {  // the data that follows is for a game that must be here by then
                            joined = true;
                            try {
                                Set<String> own = new HashSet<>();  // others that wait were picked beside this archive
                                for (Piece one : waiting) if (!outside.contains(one)) own.add(one.name);
                                for (Game one : join(false)) {
                                    last = one;
                                    if (own.contains(one.name)) here.add(game = one);
                                }
                            } catch (Refused e) {
                                if (first == null) first = e;
                            }
                        }
                        try (InputStream in = zip.getInputStream(zip.getEntry(as))) {
                            Extra extra = game_ ? null : known(name, owner, games);
                            if (extra == null && owner != null && !game_) extra = Extra.within(name, owner);
                            if (extra == null && Extra.isLoose(name)) {
                                if (game == null) continue;  // it was refused
                                extra = Extra.of(name, game);
                            }
                            for (Game one : here) if (extra == null && !game_) extra = Extra.within(name, one);
                            if (extra == null && !game_) continue;  // it has to do with none of them
                            if (extra != null && !here.isEmpty() && extra.isHere(context)) {
                                kept = true;
                                continue;
                            }
                            Game one = extra != null ? add(extra, in, progress) : add(in, progress);
                            if (one != null) last = one;
                            if (one != null && extra == null) here.add(game = one);
                        }
                    } catch (Refused e) {  // the rest may be fine
                        if (first == null) first = e;
                        if (e instanceof Damaged) refusals.add(e.getMessage());
                    } catch (IOException e) {  // one of the game's own files: its data still counts
                        if (game_ || Extra.of(name) == null || !Extra.of(name).isOwn()) throw e;
                        refusals.add("A file could not be stored: " + e.getMessage());
                    }
                }
                try {
                    Game whole = joined ? null : last(join(false));
                    if (whole != null) last = whole;
                } catch (Refused e) {
                    if (first == null) first = e;
                }
            }
            if (kept) refusals.add("Files that the game has saved here already, or fetched, were not replaced by those in the archive.");
            if (last == null && first != null) throw first;
            return last;
        }

        boolean waits() { return !waiting.isEmpty(); }

        /** Puts together what waits; null when nothing did. */
        Game join() throws IOException, Refused { return last(join(true)); }
        private static Game last(List<Game> all) { return all.isEmpty() ? null : all.get(all.size() - 1); }

        // Not yet at the end, parts whose base has not come go on waiting for it.
        private List<Game> join(boolean end) throws IOException, Refused {
            List<Game> made = new ArrayList<>();
            Refused first = null;
            while (true) {
                Piece base = null;
                for (Piece one : waiting) if (one.part == null && (base == null || one.name.equals(base.name) && one.isBetter(base))) base = one;
                if (base == null && (!end || waiting.isEmpty())) break;
                String name = base != null ? base.name : waiting.get(0).name;
                List<Piece> parts = new ArrayList<>(), twins = new ArrayList<>();
                for (Piece one : waiting) if (one != base && one.name.equals(name)) (one.part == null ? twins : parts).add(one);
                waiting.remove(base);
                waiting.removeAll(parts);
                waiting.removeAll(twins);
                try {
                    made.add(base != null ? whole(base, parts) : more(name, parts));
                } catch (Refused e) {  // another may be fine
                    refusals.add(e.getMessage());
                    if (first == null) first = e;
                } finally {
                    if (base != null) delete(base.folder);
                    for (Piece one : parts) delete(one.folder);
                    for (Piece one : twins) delete(one.folder);
                }
            }
            if (made.isEmpty() && first != null) throw first;
            return made;
        }

        private Game whole(Piece base, List<Piece> parts) throws IOException, Refused {
            if (lost != null && (base.wants || !parts.isEmpty())) throw new Refused(LOST + lost);
            Game here = Game.read(new File(games, base.name));
            if (parts.isEmpty() && here != null && !here.parts().isEmpty()) {  // it would lose the others
                if (version(here) == base.version) throw new Refused("This is only the first file of " + here.label + ", which is here already with all of its files.");
                if (base.wants) throw new Refused(FIRST + ALL);
            }
            List<Piece> used = put(parts, base.version, base.folder);
            boolean code = base.code, foreign = false;
            for (Piece one : used) code |= one.code;
            for (Piece one : parts) foreign |= one.processor() != null && !used.contains(one);
            if (!code && foreign) throw new Refused("This game has no code for this phone.");
            if (!code && base.wants) throw new Refused((used.isEmpty() ? FIRST : "The file with this game's code is missing. ") + ALL);
            return store(context, games, base.folder, replacing);
        }

        // For a game that is here already and gets a part more: its big data, or one that was forgotten.
        private Game more(String name, List<Piece> parts) throws IOException, Refused {
            if (lost != null) throw new Refused(LOST + lost);
            Game game = Game.read(new File(games, name));
            PackageInfo info = game == null ? null : context.getPackageManager().getPackageArchiveInfo(game.apk().getPath(), 0);
            if (info == null) throw new Refused("This is one part of a game that comes in several APK files (" + name + "). " + ALL);
            File incoming = new File(games, INCOMING + System.nanoTime());
            try {
                for (File file : game.apks()) {
                    File to = new File(file.equals(game.apk()) ? incoming : Game.parts(incoming), file.getName());
                    to.getParentFile().mkdirs();
                    try (FileInputStream in = new FileInputStream(file); FileOutputStream out = new FileOutputStream(to)) {
                        copy(in, out, null);
                        Game.sync(out);
                    }
                    to.setReadOnly();
                }
                if (put(parts, info.getLongVersionCode(), incoming).isEmpty()) throw new Refused("This part does not belong to the version of " + game.label + " that is here. " + ALL);
                return store(context, games, incoming, replacing);
            } finally {
                delete(incoming);
            }
        }
        private static final String LOST = "One of the files did not come, so this game was not put together, and an older copy stays as it is: ";
        private long version(Game game) {
            PackageInfo info = context.getPackageManager().getPackageArchiveInfo(game.apk().getPath(), 0);
            return info == null ? -1 : info.getLongVersionCode();
        }
        private static final String FIRST = "This game comes in several APK files, and this is only the first. ", ALL = "Pick all of its APK files together, or the .apks, .xapk or .zip they came in.";

        /** Those that this phone can use, by the names the store gave them. */
        private List<Piece> put(List<Piece> parts, long version, File home) throws IOException {
            File folder = Game.parts(home);
            boolean wide = false;
            for (Piece one : parts) wide |= one.version == version && one.isFor(wide(context));
            List<Piece> used = new ArrayList<>();
            for (Piece one : parts) {
                if (one.version != version || one.isForOthers(wide ? wide(context) : NARROW)) continue;
                boolean better = false;  // tools that cut games make some parts twice, for older and newer Androids
                for (Piece other : parts) better |= other != one && one.part.equals(other.part) && other.version == version && other.least <= Build.VERSION.SDK_INT
                        && (other.least > one.least || other.least == one.least && parts.indexOf(other) < parts.indexOf(one));
                if (better || one.least > Build.VERSION.SDK_INT) continue;
                File to = new File(folder, one.part.replaceAll("[^\\w.]", "_") + ".apk");
                if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("no room for the game's parts");
                to.delete();
                if (!new File(one.folder, "game.apk").renameTo(to)) throw new IOException("the game's parts cannot be stored");
                to.setReadOnly();
                used.add(one);
            }
            if (!used.isEmpty()) sync(folder);
            return used;
        }

        @Override public void close() {
            for (Piece one : waiting) delete(one.folder);
            waiting.clear();
            BUSY.unlock();
        }
    }

    /** One of the files that a game came in, on its way to the others. */
    private static final class Piece {
        final File folder;   // which holds it alone
        final String name;   // the game's package
        final String part;   // what the store calls it; null for the base
        final long version;
        final int least;     // the oldest Android that it is for
        final boolean wants; // the base says that others belong to it
        final boolean code;  // it has libraries

        /** `head` is what begins its manifest. */
        private Piece(File folder, XmlResourceParser head, boolean code) throws IOException, XmlPullParserException {
            this.folder = folder;
            this.code = code;
            name = head.getAttributeValue(null, "package");
            part = head.getAttributeValue(null, "split");
            version = (long) head.getAttributeIntValue(ANDROID, "versionCodeMajor", 0) << 32 | head.getAttributeIntValue(ANDROID, "versionCode", 0) & 0xffffffffL;
            boolean wants = head.getAttributeBooleanValue(ANDROID, "isSplitRequired", false) || head.getAttributeValue(ANDROID, "requiredSplitTypes") != null;
            int least = 0;
            for (int at = head.next(); at != XmlPullParser.END_DOCUMENT; at = head.next()) {
                if (at == XmlPullParser.END_TAG && head.getName().equals("manifest")) break;
                if (at != XmlPullParser.START_TAG) continue;
                if (head.getName().equals("uses-sdk")) least = head.getAttributeIntValue(ANDROID, "minSdkVersion", 0);
                else if (head.getName().equals("meta-data") && "com.android.vending.splits.required".equals(head.getAttributeValue(ANDROID, "name")))
                    wants |= head.getAttributeBooleanValue(ANDROID, "value", false);
            }
            this.wants = wants;
            this.least = least;
        }

        /** Null for a whole game, and for what is none: that is looked at closely later. Android itself says nothing about a part. */
        static Piece of(Context context, File folder, File apk) {
            boolean code = false;
            byte[] own;
            try (ZipFile zip = new ZipFile(apk)) {
                ZipEntry manifest = zip.getEntry("AndroidManifest.xml");
                if (manifest == null) return null;
                ByteArrayOutputStream all = new ByteArrayOutputStream();
                try (InputStream in = zip.getInputStream(manifest)) {
                    copy(in, all, null);
                }
                own = all.toByteArray();
                for (ZipEntry entry : Collections.list(zip.entries())) code |= entry.getName().startsWith("lib/") && entry.getName().endsWith(".so");
            } catch (IOException | RuntimeException damaged) {
                return null;
            }
            for (XmlResourceParser head : manifests(context.getPackageManager(), apk)) {
                try (XmlResourceParser xml = head) {
                    while (xml.getEventType() != XmlPullParser.START_TAG && xml.next() != XmlPullParser.END_DOCUMENT) {}
                    // Android's own files, and those of the phone's maker, are open as well: this one has the name in it.
                    String name = xml.getEventType() == XmlPullParser.START_TAG ? xml.getAttributeValue(null, "package") : null;
                    if (name == null || name.equals("android") || !has(own, name)) continue;
                    Piece piece = new Piece(folder, xml, code);
                    return piece.part != null || piece.wants || !code ? piece : null;
                } catch (IOException | XmlPullParserException | RuntimeException unread) {
                    // It is none of ours.
                }
            }
            return null;
        }

        private static boolean has(byte[] manifest, String name) {
            for (Charset as : new Charset[] {StandardCharsets.UTF_16LE, StandardCharsets.UTF_8}) try {
                if (contains(new ByteArrayInputStream(manifest), name.getBytes(as))) return true;
            } catch (IOException never) {
                return false;
            }
            return false;
        }

        // "config.arm64_v8a", or "levels.config.arm64_v8a" for what belongs to another part.
        private static final List<String> PROCESSORS = Arrays.asList("arm64_v8a", "armeabi_v7a", "armeabi", "x86", "x86_64", "mips", "mips64", "riscv64");
        private String processor() {
            String last = part.substring(part.lastIndexOf('.') + 1);
            return PROCESSORS.contains(last) ? last : null;
        }
        /** Of two bases: the newer, and of the same version the one for the newest Android up to this one. */
        boolean isBetter(Piece other) {
            boolean fits = least <= Build.VERSION.SDK_INT, others = other.least <= Build.VERSION.SDK_INT;
            return fits != others ? fits : version != other.version ? version > other.version : least > other.least;
        }
        /** `kind` begins the folder of a processor's libraries in an APK. */
        boolean isFor(String kind) { return processor() != null && ("lib/" + processor().replace('_', '-') + "/").startsWith(kind.replace('_', '-')); }
        boolean isForOthers(String kind) { return processor() != null && !isFor(kind); }
    }

    /** Puts right what was left behind when Android ended this app halfway. Whether a file was on its way in. */
    static boolean recover(Context context) {
        if (!BUSY.tryLock()) return false;  // a game is being added right now
        try {
            return finish(Game.all(context.getDataDir())) | Extra.clean(context);
        } finally {
            BUSY.unlock();
        }
    }

    private static boolean finish(File games) {
        boolean cut = false;
        File[] all = games.listFiles();
        if (all == null) return false;
        for (File left : all) {
            String name = left.getName();
            if (name.startsWith(REPLACED)) {
                File home = new File(games, name.substring(REPLACED.length()));
                if (!home.exists()) {
                    left.renameTo(home);
                    continue;
                }
                File data = new File(left, "data"), kept = new File(home, "data");
                if (data.exists() && !kept.exists() && !data.renameTo(kept)) continue;
                delete(left);
            } else if (name.startsWith(INCOMING)) {
                delete(left);
                cut = true;
            }
        }
        return cut;
    }

    /** Makes a game of what is in `incoming`: its base, and the parts it came with. */
    private static Game store(Context context, File games, File incoming, Consumer<String> replacing) throws IOException, Refused {
        File apk = new File(incoming, "game.apk");
        String name = look(context, incoming, apk);
        apk.setReadOnly();
        File home = new File(games, name);
        // A newer copy of a game keeps what it saved. Until the new copy is in
        // place the saves stay where they are.
        File before = new File(games, REPLACED + name);
        Game old = Game.read(home), fresh = Game.read(incoming);
        if (old != null && !old.isFlat() && fresh != null && fresh.isFlat()) throw new Refused("This file has none of the game's code, which the copy that is here has. That one stays.");
        if (home.exists()) replacing.accept(name);
        if (home.exists() && !home.renameTo(before)) throw new IOException("the game's older copy is in use");
        if (!incoming.renameTo(home)) {
            before.renameTo(home);
            throw new IOException("the game cannot be stored");
        }
        sync(games);
        File data = new File(before, "data");
        if (data.exists() && !data.renameTo(new File(home, "data"))) {
            delete(home);
            before.renameTo(home);
            throw new IOException("the saves cannot be kept");
        }
        delete(before);
        return Game.read(home);
    }

    // A game's own archive may have folders in it that only look like a headset's: there it counts whether such a game is here.
    private static Extra known(String name, Game owner, File games) {
        Extra extra = Extra.of(name);
        return extra == null || owner == null || extra.isFor(owner, games) ? extra : null;
    }

    // Some of Windows' programs write its own sign between folders.
    private static String place(String name) { return name.replace('\\', '/'); }

    /** The games and data files in an archive, games first; empty for a game's own file. */
    private static List<String> inside(File file, Game owner, File games_) {
        List<String> games = new ArrayList<>(), extras = new ArrayList<>(), others = new ArrayList<>(), loose = new ArrayList<>(), named = new ArrayList<>();
        try (ZipFile zip = new ZipFile(file)) {
            if (zip.getEntry("AndroidManifest.xml") != null) return games;
            for (ZipEntry entry : Collections.list(zip.entries())) {
                String as = entry.getName(), name = place(as);
                // A Mac writes a small twin of each file, with the same ending.
                if (entry.isDirectory() || name.startsWith("__MACOSX/") || name.substring(name.lastIndexOf('/') + 1).startsWith(".")) continue;
                if (name.toLowerCase(Locale.ROOT).endsWith(".apk") && !Extra.isData(name)) games.add(as);
                else if (known(name, owner, games_) != null) (Extra.of(name).isOwn() ? others : extras).add(as);
                else if (Extra.isLoose(name)) loose.add(as);
                else if (owner != null && Extra.within(name, owner) != null) extras.add(as);
                else if (Extra.isNamed(name)) named.add(as);
            }
        } catch (IOException e) {
            return games;  // it is said later what this is not
        }
        games = ofOneKind(games);
        if (games.size() == 1 || owner != null || areParts(games)) extras.addAll(loose);  // whose they are is clear
        extras.addAll(others);
        if (!games.isEmpty()) extras.addAll(named);  // a headset has a game's further files in a folder with its name
        games.addAll(extras);
        return games;
    }

    // Google's tool puts a game into its archive more than once: cut into parts, and whole for each kind of older phone.
    private static List<String> ofOneKind(List<String> games) {
        List<String> parts = new ArrayList<>(), whole = new ArrayList<>();
        for (String one : games) {
            if (place(one).startsWith("splits/") || place(one).startsWith("asset-slices/")) parts.add(one);
            else if (!place(one).startsWith("standalones/") && !place(one).startsWith("instant/")) whole.add(one);
        }
        if (!parts.isEmpty()) return parts;
        if (whole.isEmpty()) for (String one : games) if (one.contains("arm64")) whole.add(one);
        return whole.isEmpty() ? games : whole;
    }

    // One game in parts, by the names that tools give them. It is only asked where a data file has no game's name.
    private static boolean areParts(List<String> games) {
        int others = 0;
        for (String one : games) if (!one.substring(one.replace('\\', '/').lastIndexOf('/') + 1).matches("(?i)(?:split_)?(?:[\\w.]*\\.)?config[._].*|split_.*|base-.*")) others++;
        return games.size() > 1 && others <= 1;
    }

    /** Whether the game looks for its data in a file beside its APK. Unity and Unreal say so. */
    private static boolean wantsExtra(PackageInfo info) throws IOException {
        Bundle notes = info.applicationInfo.metaData;
        if (notes != null) for (String maker : new String[] {"ue4", "unreal"}) {
            String note = "com.epicgames." + maker + ".GameActivity.bPackageDataInsideApk";
            if (notes.containsKey(note)) return !notes.getBoolean(note);
        }
        for (File apk : apks(info)) try (ZipFile zip = new ZipFile(apk)) {
            if (zip.getEntry("assets/unity_obb_guid") != null) return true;  // which data file is this APK's
            ZipEntry settings = zip.getEntry("assets/bin/Data/settings.xml");  // of older Unity versions
            if (settings == null) continue;
            ByteArrayOutputStream text = new ByteArrayOutputStream();
            try (InputStream in = zip.getInputStream(settings)) {
                copy(in, text, null);
            }
            return text.toString().toLowerCase(Locale.ROOT).contains("name=\"useobb\">true");
        }
        return false;
    }

    /** Tells Android's own classes of a game's parts: resources and assets come from all of them. */
    static void name(ApplicationInfo app, File apk, List<File> parts) {
        app.sourceDir = app.publicSourceDir = apk.getPath();
        String[] places = new String[parts.size()], names = new String[parts.size()];
        for (int i = 0; i < places.length; i++) {
            places[i] = parts.get(i).getPath();
            names[i] = parts.get(i).getName().replaceFirst("\\.apk$", "");
        }
        app.splitSourceDirs = app.splitPublicSourceDirs = places.length == 0 ? null : places;
        app.splitNames = places.length == 0 ? null : names;
    }

    /** The files of the game that `info` is about, the base first. */
    private static List<File> apks(PackageInfo info) {
        List<File> all = new ArrayList<>();
        all.add(new File(info.applicationInfo.sourceDir));
        if (info.applicationInfo.splitSourceDirs != null) for (String part : info.applicationInfo.splitSourceDirs) all.add(new File(part));
        return all;
    }

    private static PackageInfo read(PackageManager packages, File apk, List<File> parts) throws Refused {
        PackageInfo info = packages.getPackageArchiveInfo(apk.getPath(), PackageManager.GET_ACTIVITIES | PackageManager.GET_SERVICES | PackageManager.GET_META_DATA);
        if (info == null || info.applicationInfo == null) {
            int wanted = needs(packages, apk);
            String known = Archives.why(apk);
            if (wanted > Build.VERSION.SDK_INT) throw new Refused("This game needs a newer Android than your phone has (API " + wanted + ").");
            throw new Damaged(known != null ? known : "This is not a game file Android can read. It may be damaged: download it again.");
        }
        name(info.applicationInfo, apk, parts);
        return info;
    }

    /** The manifests that Android can open with this file, its own among them: also of one that it does not read as an app. */
    private static List<XmlResourceParser> manifests(PackageManager packages, File apk) {
        List<XmlResourceParser> all = new ArrayList<>();
        ApplicationInfo unread = new ApplicationInfo();
        unread.packageName = "";
        unread.sourceDir = unread.publicSourceDir = apk.getPath();
        try {
            AssetManager assets = packages.getResourcesForApplication(unread).getAssets();
            for (int cookie = 1; cookie < 32; cookie++) {
                try {
                    all.add(assets.openXmlResourceParser(cookie, "AndroidManifest.xml"));
                } catch (IOException none) {
                    // Android's own files have none, or another.
                }
            }
        } catch (PackageManager.NameNotFoundException | RuntimeException unknown) {
            // Then it is no such file.
        }
        return all;
    }

    // Android reads nothing of a file that is made for later versions of it.
    private static int needs(PackageManager packages, File apk) {
        int wanted = 0;
        for (XmlResourceParser manifest : manifests(packages, apk)) {
            try (XmlResourceParser xml = manifest) {
                for (int at = xml.next(); at != XmlPullParser.END_DOCUMENT; at = xml.next())
                    if (at == XmlPullParser.START_TAG && xml.getName().equals("uses-sdk")) wanted = Math.max(wanted, xml.getAttributeIntValue(ANDROID, "minSdkVersion", 0));
            } catch (IOException | XmlPullParserException | RuntimeException unknown) {
                // Then it is no such file.
            }
        }
        return wanted > Build.VERSION.SDK_INT ? wanted : 0;
    }

    private static void describe(Context context, PackageInfo info, File home, String screen, boolean prepared) throws IOException {
        CharSequence label = context.getPackageManager().getApplicationLabel(info.applicationInfo);
        List<String> helpers = new ArrayList<>(), services = parts(info.services, null, helpers);
        Game.write(home, info.packageName, label.length() == 0 ? info.packageName : label.toString(), screen, info.applicationInfo.className,
                parts(info.activities, screen, null), services, helpers, prepared ? Collections.emptyMap() : names(context, info, new File(home, "lib")), wantsExtra(info),
                libraries(info, wide(context)).containsKey(Names.OLD) || libraries(info, NARROW).containsKey(Names.OLD), asksBroker(info, wide(context)), movesByArms(info), namesShared(info), prepared);
    }

    // The names in a Unity game's own code. Gorilla Tag's way to move is free for all to use, and hundreds of games do.
    private static final String[] CODE = {"assets/bin/Data/Managed/Metadata/global-metadata.dat", "assets/bin/Data/Managed/Assembly-CSharp.dll"},
            ARMS = {"GorillaLocomotion", "unStickDistance"};
    private static boolean movesByArms(PackageInfo info) throws IOException {
        for (File apk : apks(info)) try (ZipFile zip = new ZipFile(apk)) {
            for (String file : CODE) for (String sign : ARMS) {
                ZipEntry code = zip.getEntry(file);
                if (code == null) continue;
                try (InputStream in = zip.getInputStream(code)) {
                    if (contains(in, sign.getBytes(StandardCharsets.US_ASCII))) return true;
                }
            }
        }
        return false;
    }

    // Places in the phone's storage that all apps share, but not a game's own folder there. Its code has them in letters of one byte or of two.
    private static final Pattern SHARED = Pattern.compile("(?:/sdcard|/storage/emulated(?:/0|/legacy)?+)(?!/Android/)");
    private static boolean namesShared(PackageInfo info) throws IOException {
        for (File apk : apks(info)) try (ZipFile zip = new ZipFile(apk)) {
            for (String file : CODE) {
                ZipEntry code = zip.getEntry(file);
                if (code == null) continue;
                try (InputStream in = zip.getInputStream(code)) {
                    if (namesShared(in)) return true;
                }
            }
        }
        return false;
    }
    static boolean namesShared(InputStream in) throws IOException {
        byte[] piece = new byte[1 << 16];
        StringBuilder text = new StringBuilder();
        for (int n = in.read(piece); ; n = in.read(piece)) {
            for (int i = 0; i < n; i++) if (piece[i] != 0) text.append((char) (piece[i] & 0xff));
            int whole = n < 0 ? text.length() : Math.max(0, text.length() - 64);  // what begins later is looked at with the next piece
            Matcher m = SHARED.matcher(text);
            if (m.find() && m.start() < whole) return true;
            if (n < 0) return false;
            text.delete(0, whole);
        }
    }

    /** Khronos' loader inside one of the game's own libraries. The engines most games are made with keep it apart. */
    private static boolean asksBroker(PackageInfo info, String kind) throws IOException {
        Map<String, File> all = libraries(info, kind);
        for (String engine : new String[] {"libunity.so", "libUE4.so", "libUnreal.so", "libgodot_android.so"}) if (all.containsKey(engine)) return false;
        byte[] sign = Broker.NAME.getBytes(StandardCharsets.US_ASCII);
        for (File apk : new HashSet<>(all.values())) try (ZipFile zip = new ZipFile(apk)) {
            for (Map.Entry<String, File> library : all.entrySet()) {
                if (Names.isOurs(library.getKey()) || !library.getValue().equals(apk)) continue;
                try (InputStream in = zip.getInputStream(zip.getEntry(kind + library.getKey()))) {
                    if (contains(in, sign)) return true;
                }
            }
        }
        return false;
    }

    private static boolean contains(InputStream in, byte[] sign) throws IOException {
        byte[] piece = new byte[1 << 16];
        int kept = 0;  // the end of the piece before, in which it may begin
        for (int n; (n = in.read(piece, kept, piece.length - kept)) > 0; ) {
            int size = kept + n;
            next: for (int i = 0; i + sign.length <= size; i++) {
                for (int j = 0; j < sign.length; j++) if (piece[i + j] != sign[j]) continue next;
                return true;
            }
            kept = Math.min(size, sign.length - 1);
            System.arraycopy(piece, size - kept, piece, 0, kept);
        }
        return false;
    }

    /** For 64-bit processors, or else for the older 32-bit ones, and which of the game's files each is in. */
    private static Map<String, File> libraries(PackageInfo info, String kind) throws IOException {
        Map<String, File> names = new TreeMap<>();
        for (File apk : apks(info)) try (ZipFile zip = new ZipFile(apk)) {
            for (ZipEntry entry : Collections.list(zip.entries())) if (Game.library(entry.getName(), kind) != null) names.putIfAbsent(Game.library(entry.getName(), kind), apk);
        }
        return names;
    }
    private static Map<String, String> names(Context context, PackageInfo info, File unpacked) throws IOException {
        Set<String> wide = libraries(info, wide(context)).keySet();
        if (wide.isEmpty()) return Names.of(libraries(info, NARROW).keySet(), true);
        Map<String, String> names = Names.of(wide, false);
        if (!wide.contains(Names.SYSTEM) && Names.isNeeded(unpacked, Names.SYSTEM)) names.put(Names.SYSTEM, Names.NO_SYSTEM);
        return names;
    }

    /** For a game that was added by an older version of this app: what that did not keep. */
    static Game complete(Context context, Game game) throws IOException, Refused {
        PackageInfo info = read(context.getPackageManager(), game.apk(), game.parts());
        manifest(context.getPackageManager(), info);
        describe(context, info, game.home, game.screen, game.prepared);
        return Game.read(game.home);
    }

    // This app has places for so many (Parts): the game's own come before those of the libraries in it.
    private static final String[] LIBRARIES_OF_OTHERS = {"com.google.", "com.android.", "android", "com.facebook.", "com.unity3d.services.", "com.unity3d.ads.",
            "com.applovin.", "com.ironsource.", "com.vungle.", "com.chartboost.", "com.amazon.", "com.onesignal."};
    private static List<String> parts(ComponentInfo[] all, String without, List<String> apart) {
        List<String> own = new ArrayList<>(), others = new ArrayList<>();
        if (all != null) for (ComponentInfo part : all) {
            if (part instanceof ActivityInfo && ((ActivityInfo) part).targetActivity != null) continue;  // another name for one of the others
            if (part.name.equals(without) || own.contains(part.name) || others.contains(part.name) || apart != null && apart.contains(part.name)) continue;
            // Unreal has services that prepare its pictures, each in a process of its own. Without them it does that itself, and a
            // browser's need more of them than there are here. Others set a game up, and some end their process when they are done.
            if (part instanceof ServiceInfo && part.processName != null && !part.processName.equals(part.applicationInfo.processName)) {
                boolean alone = (((ServiceInfo) part).flags & ServiceInfo.FLAG_ISOLATED_PROCESS) != 0 || part.name.startsWith("com.epicgames.");
                for (String browser : new String[] {"org.mozilla.", "org.chromium."}) alone |= part.name.startsWith(browser);
                if (!alone) apart.add(part.name);
                continue;
            }
            boolean library = false;
            for (String other : LIBRARIES_OF_OTHERS) library |= part.name.startsWith(other);
            (library ? others : own).add(part.name);
        }
        own.addAll(others);
        if (apart != null) own.addAll(apart);
        return own;
    }

    private static Manifest manifest(PackageManager packages, PackageInfo info) throws IOException, Refused {
        Manifest manifest;
        try {
            manifest = new Manifest(packages.getResourcesForApplication(info.applicationInfo).getAssets(), info.packageName);
        } catch (PackageManager.NameNotFoundException | XmlPullParserException e) {
            throw new Refused("This game's description cannot be read.");
        }
        // Google's rule for apps that open other apps: one that asks not to be is left alone.
        if (manifest.secureOnly) throw new Refused("This game's maker does not allow it to be opened inside another app.");
        return manifest;
    }

    private static String look(Context context, File folder, File apk) throws IOException, Refused {
        PackageManager packages = context.getPackageManager();
        PackageInfo info = read(packages, apk, Game.within(Game.parts(folder)));
        ApplicationInfo app = info.applicationInfo;

        Manifest manifest = manifest(packages, info);
        if (manifest.split) throw new Refused("This is only one part of a game. It needs the whole APK.");
        if (manifest.screen == null) throw new Refused("This file has no game to start.");

        Map<String, File> names = libraries(info, wide(context));
        if (names.isEmpty()) {
            Map<String, File> narrow = libraries(info, NARROW);
            // Android itself runs what has none at all.
            if (narrow.isEmpty() && !libraries(info, "lib/").isEmpty()) throw new Refused("This game has no code for this phone.");
            if (!narrow.isEmpty() && !new File(context.getApplicationInfo().nativeLibraryDir, Names.TRANSLATOR).exists())
                throw new Refused("This is a 32-bit game, which this version of Pocket VR cannot play.");
            // The translator guards memory by the pages of 4 KB that 32-bit code counts on.
            if (!narrow.isEmpty() && Os.sysconf(OsConstants._SC_PAGESIZE) != 4096)
                throw new Refused("This is a 32-bit game. It needs a phone whose memory has pages of 4 KB, and this one's are larger.");
            if (!narrow.isEmpty() && !narrow.containsValue(apk)) throw new Refused("This is a 32-bit game in several files, which Pocket VR cannot play yet.");  // the translator reads the first
        }
        boolean prepared = names.containsKey("libventure_phone_runtime.so");
        File libraries = new File(folder, "lib");
        if (!libraries.mkdirs()) throw new IOException("no room for the game's libraries");
        for (File from : new HashSet<>(names.values())) try (ZipFile zip = new ZipFile(from)) {
            for (Map.Entry<String, File> library : names.entrySet()) {
                if (!library.getValue().equals(from) || !prepared && Names.isOurs(library.getKey())) continue;
                File file = new File(libraries, library.getKey());
                try (InputStream in = zip.getInputStream(zip.getEntry(wide(context) + library.getKey())); FileOutputStream out = new FileOutputStream(file)) {
                    copy(in, out, null);
                    Game.sync(out);
                }
                file.setReadOnly();
            }
        }
        describe(context, info, folder, manifest.screen, prepared);
        Icons.keep(packages, app, folder);
        return info.packageName;
    }

    /** What PackageManager does not tell about a file: which screen starts it, and what it asks of apps like this one. */
    private static final class Manifest {
        String screen;
        boolean secureOnly, split;

        Manifest(AssetManager assets, String wanted) throws IOException, XmlPullParserException {
            for (int cookie = 1; cookie < 32; cookie++) {
                try (XmlResourceParser xml = assets.openXmlResourceParser(cookie, "AndroidManifest.xml")) {
                    if (read(xml, wanted)) return;
                } catch (IOException none) {
                    // Android's own files have none, or another.
                }
            }
            throw new IOException("no manifest");
        }

        private boolean read(XmlResourceParser xml, String wanted) throws IOException, XmlPullParserException {
            String activity = null, immersive = null, first = null;
            boolean main = false, launcher = false, vr = false;
            for (int event = xml.getEventType(); event != XmlPullParser.END_DOCUMENT; event = xml.next()) {
                String tag = xml.getName();
                if (event == XmlPullParser.START_TAG) {
                    String name = xml.getAttributeValue(ANDROID, "name");
                    switch (tag) {
                        case "manifest":
                            if (!wanted.equals(xml.getAttributeValue(null, "package"))) return false;
                            split = xml.getAttributeValue(null, "split") != null;
                            break;
                        case "property":
                            if ("REQUIRE_SECURE_ENV".equals(name)) {
                                String value = xml.getAttributeValue(ANDROID, "value");
                                secureOnly = !("false".equals(value) || "0".equals(value));
                            }
                            break;
                        case "activity":
                        case "activity-alias":
                            activity = full(wanted, tag.equals("activity") ? name : xml.getAttributeValue(ANDROID, "targetActivity"));
                            if (!xml.getAttributeBooleanValue(ANDROID, "enabled", true)) activity = null;
                            break;
                        case "intent-filter":
                            main = launcher = vr = false;
                            break;
                        case "action":
                            main |= "android.intent.action.MAIN".equals(name);
                            break;
                        case "category":
                            launcher |= "android.intent.category.LAUNCHER".equals(name);
                            vr |= "com.oculus.intent.category.VR".equals(name);
                            break;
                        default:
                            break;
                    }
                } else if (event == XmlPullParser.END_TAG && tag.equals("manifest")) {
                    break;  // some tools leave the file too short after that, and Android does not look there
                } else if (event == XmlPullParser.END_TAG && activity != null) {
                    if (tag.equals("intent-filter") && main) {
                        if (launcher && screen == null) screen = activity;
                        if (vr && immersive == null) immersive = activity;
                        if (first == null) first = activity;
                    }
                    if (tag.equals("activity") || tag.equals("activity-alias")) activity = null;
                }
            }
            if (screen == null) screen = immersive != null ? immersive : first;
            return true;
        }

        private static String full(String name, String type) {
            if (type == null) return null;
            return type.startsWith(".") ? name + type : type.contains(".") ? type : name + "." + type;
        }
    }

    static void copy(InputStream in, OutputStream out, Progress progress) throws IOException {
        byte[] block = new byte[1 << 20];
        long done = 0;
        for (int n = in.read(block); n >= 0; n = in.read(block)) {
            out.write(block, 0, n);
            done += n;
            if (progress != null) progress.at(done);
        }
    }

    static void delete(File file) {
        File[] inside = file.listFiles();
        if (inside != null) for (File f : inside) delete(f);
        file.delete();
    }
}
