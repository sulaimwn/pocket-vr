package com.flatplay.lab;

import android.app.Activity;
import android.app.Application;
import android.app.Service;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Properties;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

import dalvik.system.PathClassLoader;

/** Has ClassMaker write the child classes a game needs, and keeps them beside it. */
final class Children {
    private static final String VERSION = "5", LIST = "children", CLASSES = "children.dex", OPENED = "opened-";

    private Children() {}

    /**
     * Looks at the game's classes, without running any of them, and writes what is
     * missing. Reads the whole class file: not on the main thread.
     */
    static void prepare(Game game) throws IOException {
        // A game that an older version of the app added may be opened before its details are complete (from Android's list of what
        // was open last): its parts are looked for again when they are.
        String version = game.complete ? VERSION : VERSION + " without its details";
        if (version.equals(load(game).getProperty("version"))) return;
        for (File old : game.home.listFiles((folder, name) -> name.equals(LIST) || name.equals(CLASSES) || name.startsWith(OPENED))) old.delete();
        StringBuilder all = new StringBuilder();
        for (File apk : game.apks()) all.append(all.length() == 0 ? "" : File.pathSeparator).append(apk.getPath());
        ClassLoader loader = new PathClassLoader(all.toString(), ClassLoader.getSystemClassLoader().getParent());
        ClassMaker maker = new ClassMaker();
        Map<String, Set<String>> locked = new HashMap<>();
        Map<String, String> halves = new HashMap<>(), names = new HashMap<>();  // which of .NET's classes each part is, and .NET's names of those
        Properties list = new Properties();
        for (String type : game.all()) {
            Set<String> fixed = new HashSet<>();
            String wrong = look(loader, type, type.equals(game.application) ? Application.class : game.services.contains(type) ? Service.class : Activity.class,
                    locked, fixed);
            if (wrong != null) {
                list.setProperty("not." + type, wrong);
                continue;
            }
            String half = type.equals(game.application) ? null : half(loader, type);  // an application gets its half later, by itself
            if (half != null) {
                halves.put(type, half);
                names.put(half, "");
            }
            if (type.equals(game.application)) maker.application(type, fixed);
            else if (game.services.contains(type)) maker.service(type, fixed, half != null);
            else maker.screen(type, fixed, half != null);
        }
        if (!game.application.equals(Game.PLAIN)) maker.application(Game.PLAIN, Collections.emptySet());  // in case the game's own does not work out

        StringBuilder files = new StringBuilder(CLASSES);
        store(new File(game.home, CLASSES), maker.write());
        List<File> apks = game.apks();
        for (int i = 0; i < apks.size() && !(locked.isEmpty() && names.isEmpty()); i++) {
            try (ZipFile apk = new ZipFile(apks.get(i))) {
                for (ZipEntry entry : Collections.list(apk.entries())) {
                    if (!entry.getName().matches("classes\\d*\\.dex")) continue;
                    byte[] content = read(apk.getInputStream(entry), (int) entry.getSize());
                    if (!names.isEmpty()) Unlocker.readNames(content, names);
                    byte[] opened = locked.isEmpty() ? null : Unlocker.unlock(content, locked);
                    if (opened == null) continue;
                    String as = OPENED + (i == 0 ? "" : i + "-") + entry.getName();
                    store(new File(game.home, as), opened);
                    files.append(File.pathSeparator).append(as);
                }
            }
        }
        for (Map.Entry<String, String> half : halves.entrySet()) list.setProperty("half." + half.getKey(), names.get(half.getValue()));
        list.setProperty("files", files.toString());
        list.setProperty("version", version);
        File fresh = new File(game.home, LIST + ".new");
        try (FileOutputStream out = new FileOutputStream(fresh)) {
            list.store(out, null);
        }
        if (!fresh.renameTo(new File(game.home, LIST))) throw new IOException("the game's parts cannot be stored");
    }

    /** The class files to put before the game's own. */
    static List<File> files(Game game) {
        List<File> files = new ArrayList<>();
        for (String name : load(game).getProperty("files", "").split(File.pathSeparator)) if (!name.isEmpty()) files.add(new File(game.home, name));
        return files;
    }

    /** Why a part of the game cannot be opened; null when it can. */
    static String wrong(Game game, String type) { return load(game).getProperty("not." + type); }

    /** What .NET calls its half of a part of the game; null for a part that has none. */
    static String half(Game game, String type) { return load(game).getProperty("half." + type); }

    // Programs written for .NET have a class of this kind for each of their own, which makes the other half in its constructor.
    private static String half(ClassLoader loader, String name) {
        try {
            for (Class<?> c = Class.forName(name, false, loader); c != null && c.getClassLoader() == loader; c = c.getSuperclass())
                for (Class<?> says : c.getInterfaces()) if (says.getName().equals("mono.android.IGCUserPeer")) return c.getName();
        } catch (ClassNotFoundException | LinkageError unknown) {
            // Then it is no such program.
        }
        return null;
    }

    /** Null when `type` can have a child. `locked` gathers what has to be unlocked first, `fixed` what a child must leave alone. */
    private static String look(ClassLoader loader, String name, Class<?> kind, Map<String, Set<String>> locked, Set<String> fixed) {
        Class<?> type;
        try {
            type = Class.forName(name, false, loader);
        } catch (ClassNotFoundException | LinkageError e) {
            return "it is not in the game (" + e + ")";
        }
        if (!kind.isAssignableFrom(type)) return "it is no " + kind.getSimpleName();
        if (Modifier.isAbstract(type.getModifiers())) return "it is only half a class";
        // .NET's newest way looks its half up by the exact name of the class, which a child does not have.
        for (Class<?> c = type; c != null && c.getClassLoader() == loader; c = c.getSuperclass())
            for (Class<?> says : c.getInterfaces()) if (says.getName().equals("net.dot.jni.GCUserPeerable")) return "it is made with a kind of .NET that has to be installed";
        try {
            if (Modifier.isPrivate(type.getDeclaredConstructor().getModifiers())) return "it does not let itself be made";
        } catch (NoSuchMethodException e) {
            return "it cannot be made without more details";
        } catch (LinkageError unknown) {
            // Something in it is only on a headset. It may still work.
        }
        if (Modifier.isFinal(type.getModifiers())) locked.computeIfAbsent(name, n -> new HashSet<>());
        for (Class<?> c = type; c != null && c.getClassLoader() == loader; c = c.getSuperclass()) {
            Method[] methods;
            try {
                methods = c.getDeclaredMethods();
            } catch (LinkageError unknown) {
                continue;
            }
            for (Method m : methods) {
                if (!Modifier.isFinal(m.getModifiers())) continue;
                switch (m.getName()) {
                    case "attachBaseContext":
                    case "onCreate":  // without these a game sees nothing of itself
                        locked.computeIfAbsent(c.getName(), n -> new HashSet<>()).add(m.getName());
                        break;
                    case "onNewIntent":
                    case "setRequestedOrientation":
                    case "startActivityForResult":
                    case "startActivityIfNeeded":
                    case "startActivities":
                    case "finishAndRemoveTask":
                    case "onRequestPermissionsResult":
                    case "onStartCommand":
                    case "onBind":
                    case "onDestroy":
                        fixed.add(m.getName());
                        break;
                    default:
                        break;
                }
            }
        }
        return null;
    }

    private static Properties load(Game game) {
        Properties p = new Properties();
        try (FileInputStream in = new FileInputStream(new File(game.home, LIST))) {
            p.load(in);
        } catch (IOException ignored) {
            // Not prepared yet.
        }
        return p;
    }

    private static byte[] read(InputStream in, int size) throws IOException {
        byte[] all = new byte[size];
        try (InputStream from = in) {
            for (int at = 0, n; at < size; at += n) {
                n = from.read(all, at, size - at);
                if (n < 0) throw new IOException("the game's file ends too soon");
            }
        }
        return all;
    }

    // Android 14 loads only code that nobody can write to any more.
    private static void store(File file, byte[] content) throws IOException {
        file.delete();
        try (FileOutputStream out = new FileOutputStream(file)) {
            out.write(content);
        }
        if (!file.setReadOnly()) throw new IOException("the game's parts cannot be stored");
    }
}
