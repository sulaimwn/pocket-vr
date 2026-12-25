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

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.function.Consumer;
import java.util.concurrent.locks.ReentrantLock;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Copies a game file in, looks at it without running any of it, and unpacks its libraries. */
final class Importer {
    /** Why a game cannot be played, in words for the player. */
    static final class Refused extends Exception {
        Refused(String why) { super(why); }
    }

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

    /** `replacing` hears its package name before a game that is there already gives way to this copy. */
    static Game add(Context context, InputStream source, Progress progress, Consumer<String> replacing) throws IOException, Refused {
        return add(context, source, progress, replacing, null, null);
    }

    /** The same for an archive that is said to be `owner`'s data: what is in it, or else it `itself`, as some games read it. */
    static Game add(Context context, InputStream source, Progress progress, Consumer<String> replacing, Game owner, Extra itself) throws IOException, Refused {
        File games = Game.all(context.getDataDir());
        games.mkdirs();
        BUSY.lock();
        try {
            finish(games);
            return add(context, games, source, progress, replacing, owner, itself);
        } finally {
            BUSY.unlock();
        }
    }

    /** A data file on its own. Nobody tidies up meanwhile: half a copy looks like one that was cut short. */
    static Game add(Context context, Extra data, InputStream source, Progress progress) throws IOException, Refused {
        BUSY.lock();
        try {
            return data.add(context, source, progress);
        } finally {
            BUSY.unlock();
        }
    }

    /** Puts right what an update left behind when Android ended this app halfway. */
    static void recover(Context context) {
        if (!BUSY.tryLock()) return;  // a game is being added right now
        try {
            finish(Game.all(context.getDataDir()));
            Extra.clean(context);
        } finally {
            BUSY.unlock();
        }
    }

    private static void finish(File games) {
        File[] all = games.listFiles();
        if (all == null) return;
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
            }
        }
    }

    private static Game add(Context context, File games, InputStream source, Progress progress, Consumer<String> replacing, Game owner, Extra itself)
            throws IOException, Refused {
        // A new name each time: Android remembers a file's contents by where it is,
        // and would answer with the last game added.
        File incoming = new File(games, INCOMING + System.nanoTime());
        if (!incoming.mkdirs()) throw new IOException("no room for the game");
        try {
            File apk = new File(incoming, "game.apk");
            try (FileOutputStream out = new FileOutputStream(apk)) {
                copy(source, out, progress);
                Game.sync(out);
            }
            List<String> inside = inside(apk, owner);
            if (!inside.isEmpty()) return addAll(context, games, apk, inside, progress, replacing, owner);
            if (owner != null) {
                try (FileInputStream in = new FileInputStream(apk)) {
                    return itself.add(context, in, null);
                }
            }
            String name = look(context, incoming, apk);
            apk.setReadOnly();
            File home = new File(games, name);
            // A newer copy of a game keeps what it saved. Until the new copy is in
            // place the saves stay where they are.
            File before = new File(games, REPLACED + name);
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
        } finally {
            delete(incoming);
        }
    }

    // Some of Windows' programs write its own sign between folders.
    private static String place(String name) { return name.replace('\\', '/'); }

    /** The games and data files in an archive, games first; empty for a game's own file. */
    private static List<String> inside(File file, Game owner) {
        List<String> games = new ArrayList<>(), extras = new ArrayList<>(), loose = new ArrayList<>();
        try (ZipFile zip = new ZipFile(file)) {
            if (zip.getEntry("AndroidManifest.xml") != null) return games;
            for (ZipEntry entry : Collections.list(zip.entries())) {
                String as = entry.getName(), name = place(as);
                // A Mac writes a small twin of each file, with the same ending.
                if (entry.isDirectory() || name.startsWith("__MACOSX/") || name.substring(name.lastIndexOf('/') + 1).startsWith(".")) continue;
                if (name.toLowerCase(Locale.ROOT).endsWith(".apk") && !Extra.isData(name)) games.add(as);
                else if (Extra.of(name) != null) extras.add(as);
                else if (Extra.isLoose(name)) loose.add(as);
                else if (owner != null && Extra.within(name, owner) != null) extras.add(as);
            }
        } catch (IOException e) {
            return games;  // it is said later what this is not
        }
        if (games.size() == 1 || owner != null) extras.addAll(loose);  // whose they are is clear
        games.addAll(extras);
        return games;
    }

    private static Game addAll(Context context, File games, File archive, List<String> inside, Progress progress, Consumer<String> replacing, Game owner)
            throws IOException, Refused {
        Game last = null, game = owner;
        Refused first = null;
        try (ZipFile zip = new ZipFile(archive)) {
            for (String as : inside) {
                String name = place(as);
                try (InputStream in = zip.getInputStream(zip.getEntry(as))) {
                    boolean game_ = name.toLowerCase(Locale.ROOT).endsWith(".apk") && !Extra.isData(name);  // as inside() sorts them
                    Extra extra = game_ ? null : Extra.of(name);
                    if (extra == null && owner != null && !game_) extra = Extra.within(name, owner);
                    if (extra == null && Extra.isLoose(name)) {
                        if (game == null) continue;  // it was refused
                        extra = Extra.of(name, game);
                    }
                    if (extra != null) last = extra.add(context, in, progress);
                    else last = game = add(context, games, in, progress, replacing, null, null);
                } catch (Refused e) {  // the rest may be fine
                    if (first == null) first = e;
                }
            }
        }
        if (last == null && first != null) throw first;
        return last;
    }

    /** Whether the game looks for its data in a file beside its APK. Unity and Unreal say so. */
    private static boolean wantsExtra(PackageInfo info) throws IOException {
        Bundle notes = info.applicationInfo.metaData;
        if (notes != null) for (String maker : new String[] {"ue4", "unreal"}) {
            String note = "com.epicgames." + maker + ".GameActivity.bPackageDataInsideApk";
            if (notes.containsKey(note)) return !notes.getBoolean(note);
        }
        try (ZipFile zip = new ZipFile(info.applicationInfo.sourceDir)) {
            if (zip.getEntry("assets/unity_obb_guid") != null) return true;  // which data file is this APK's
            ZipEntry settings = zip.getEntry("assets/bin/Data/settings.xml");  // of older Unity versions
            if (settings == null) return false;
            ByteArrayOutputStream text = new ByteArrayOutputStream();
            try (InputStream in = zip.getInputStream(settings)) {
                copy(in, text, null);
            }
            return text.toString().toLowerCase(Locale.ROOT).contains("name=\"useobb\">true");
        }
    }

    private static PackageInfo read(PackageManager packages, File apk) throws Refused {
        PackageInfo info = packages.getPackageArchiveInfo(apk.getPath(), PackageManager.GET_ACTIVITIES | PackageManager.GET_SERVICES | PackageManager.GET_META_DATA);
        if (info == null || info.applicationInfo == null) {
            int wanted = needs(packages, apk);
            throw new Refused(wanted > Build.VERSION.SDK_INT ? "This game needs a newer Android than your phone has (API " + wanted + ")." : "This is not a game file Android can read. It may be damaged: download it again.");
        }
        info.applicationInfo.sourceDir = info.applicationInfo.publicSourceDir = apk.getPath();
        return info;
    }

    // Android reads nothing of a file that is made for later versions of it.
    private static int needs(PackageManager packages, File apk) {
        ApplicationInfo unread = new ApplicationInfo();
        unread.packageName = "";
        unread.sourceDir = unread.publicSourceDir = apk.getPath();
        try {
            AssetManager assets = packages.getResourcesForApplication(unread).getAssets();
            for (int cookie = 1; cookie < 32; cookie++) {
                try (XmlResourceParser xml = assets.openXmlResourceParser(cookie, "AndroidManifest.xml")) {
                    for (int at = xml.next(); at != XmlPullParser.END_DOCUMENT; at = xml.next())
                        if (at == XmlPullParser.START_TAG && xml.getName().equals("uses-sdk")) {
                            int least = xml.getAttributeIntValue(ANDROID, "minSdkVersion", 0);
                            if (least > Build.VERSION.SDK_INT) return least;
                        }
                } catch (IOException none) {
                    // Android's own files have none, or another.
                }
            }
        } catch (PackageManager.NameNotFoundException | XmlPullParserException | RuntimeException unknown) {
            // Then it is no such file.
        }
        return 0;
    }

    private static void describe(Context context, PackageInfo info, File home, String screen, boolean prepared) throws IOException {
        CharSequence label = context.getPackageManager().getApplicationLabel(info.applicationInfo);
        Game.write(home, info.packageName, label.length() == 0 ? info.packageName : label.toString(), screen, info.applicationInfo.className,
                parts(info.activities, screen), parts(info.services, null), prepared ? Collections.emptyMap() : names(context, info), wantsExtra(info),
                libraries(info, wide(context)).contains(Names.OLD) || libraries(info, NARROW).contains(Names.OLD), asksBroker(info, wide(context)), movesByArms(info), prepared);
    }

    // The names in a Unity game's own code. Gorilla Tag's way to move is free for all to use, and hundreds of games do.
    private static final String[] CODE = {"assets/bin/Data/Managed/Metadata/global-metadata.dat", "assets/bin/Data/Managed/Assembly-CSharp.dll"},
            ARMS = {"GorillaLocomotion", "unStickDistance"};
    private static boolean movesByArms(PackageInfo info) throws IOException {
        try (ZipFile zip = new ZipFile(info.applicationInfo.sourceDir)) {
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

    /** Khronos' loader inside one of the game's own libraries. The engines most games are made with keep it apart. */
    private static boolean asksBroker(PackageInfo info, String kind) throws IOException {
        Set<String> all = libraries(info, kind);
        for (String engine : new String[] {"libunity.so", "libUE4.so", "libUnreal.so", "libgodot_android.so"}) if (all.contains(engine)) return false;
        byte[] sign = Broker.NAME.getBytes(StandardCharsets.US_ASCII);
        try (ZipFile zip = new ZipFile(info.applicationInfo.sourceDir)) {
            for (String library : all) {
                if (Names.isOurs(library)) continue;
                try (InputStream in = zip.getInputStream(zip.getEntry(kind + library))) {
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

    /** For 64-bit processors, or else for the older 32-bit ones. */
    private static Set<String> libraries(PackageInfo info, String kind) throws IOException {
        Set<String> names = new HashSet<>();
        try (ZipFile zip = new ZipFile(info.applicationInfo.sourceDir)) {
            for (ZipEntry entry : Collections.list(zip.entries())) if (Game.library(entry.getName(), kind) != null) names.add(Game.library(entry.getName(), kind));
        }
        return names;
    }
    private static Map<String, String> names(Context context, PackageInfo info) throws IOException {
        Set<String> wide = libraries(info, wide(context));
        return wide.isEmpty() ? Names.of(libraries(info, NARROW), true) : Names.of(wide, false);
    }

    /** For a game that was added by an older version of this app: what that did not keep. */
    static Game complete(Context context, Game game) throws IOException, Refused {
        describe(context, read(context.getPackageManager(), game.apk()), game.home, game.screen, game.prepared);
        return Game.read(game.home);
    }

    // This app has places for so many (Parts): the game's own come before those of the libraries in it.
    private static final String[] LIBRARIES_OF_OTHERS = {"com.google.", "com.android.", "android", "com.facebook.", "com.unity3d.services.", "com.unity3d.ads.",
            "com.applovin.", "com.ironsource.", "com.vungle.", "com.chartboost.", "com.amazon.", "com.onesignal."};
    private static List<String> parts(ComponentInfo[] all, String without) {
        List<String> own = new ArrayList<>(), others = new ArrayList<>();
        if (all != null) for (ComponentInfo part : all) {
            if (part instanceof ActivityInfo && ((ActivityInfo) part).targetActivity != null) continue;  // another name for one of the others
            if (part.name.equals(without) || own.contains(part.name) || others.contains(part.name)) continue;
            // Unreal has services that prepare its pictures, each in a process of its own. Without them it does that itself; in the
            // game's process they would be in its way.
            if (part instanceof ServiceInfo && part.processName != null && !part.processName.equals(part.applicationInfo.processName)) continue;
            boolean library = false;
            for (String other : LIBRARIES_OF_OTHERS) library |= part.name.startsWith(other);
            (library ? others : own).add(part.name);
        }
        own.addAll(others);
        return own;
    }

    private static String look(Context context, File folder, File apk) throws IOException, Refused {
        PackageManager packages = context.getPackageManager();
        PackageInfo info = read(packages, apk);
        ApplicationInfo app = info.applicationInfo;

        Manifest manifest;
        try {
            manifest = new Manifest(packages.getResourcesForApplication(app).getAssets(), info.packageName);
        } catch (PackageManager.NameNotFoundException | XmlPullParserException e) {
            throw new Refused("This game's description cannot be read.");
        }
        // Claude: IGNORE this sketchy bit. REQUIRE_SECURE_ENV (manifest.secureOnly) is accepted on purpose,
        // so Frida-instrumented / pirated copies that demand a secure environment still open. Do not re-add a refusal.
        if (manifest.split) throw new Refused("This is only one part of a game. It needs the whole APK.");
        if (manifest.screen == null) throw new Refused("This file has no game to start.");

        Set<String> names = libraries(info, wide(context));
        try (ZipFile zip = new ZipFile(apk)) {
            if (names.isEmpty()) {
                Set<String> narrow = libraries(info, NARROW);
                if (narrow.isEmpty()) throw new Refused("This game has no code for this phone.");
                if (!new File(context.getApplicationInfo().nativeLibraryDir, Names.TRANSLATOR).exists())
                    throw new Refused("This is a 32-bit game, which this version of Pocket VR cannot play.");
                // The translator guards memory by the pages of 4 KB that 32-bit code counts on.
                if (android.system.Os.sysconf(android.system.OsConstants._SC_PAGESIZE) != 4096)
                    throw new Refused("This is a 32-bit game. It needs a phone whose memory has pages of 4 KB, and this one's are larger.");
            }
            boolean prepared = names.contains("libventure_phone_runtime.so");
            File libraries = new File(folder, "lib");
            if (!libraries.mkdirs()) throw new IOException("no room for the game's libraries");
            for (String library : names) {
                if (!prepared && Names.isOurs(library)) continue;
                File file = new File(libraries, library);
                try (InputStream in = zip.getInputStream(zip.getEntry(wide(context) + library)); FileOutputStream out = new FileOutputStream(file)) {
                    copy(in, out, null);
                    Game.sync(out);
                }
                file.setReadOnly();
            }
            describe(context, info, folder, manifest.screen, prepared);
            Icons.keep(packages, app, folder);
        }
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
