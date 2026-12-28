package com.flatplay.lab;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Properties;
import java.util.Set;
import java.util.TreeMap;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * One imported game: an unchanged copy of its APK, its libraries unpacked, and
 * a folder of its own for what it saves. Uses only java.* so that GameFactory
 * can read it before there is an application.
 */
final class Game {
    static final String PROCESS = ":game", HELPER = ":helper";
    static final String PLAIN = "android.app.Application";  // the application of a game that has none of its own
    private static final String DETAILS = "8";              // a new number when more is kept about a game

    final File home;             // <app data>/files/games/<package>
    final String name;           // the game's package
    final String label;
    final String screen;         // the activity it starts with
    final String application;    // its own application class, or PLAIN
    final List<String> screens;  // its other screens, the likeliest first
    final List<String> services;
    final List<String> helpers;  // those of them that its maker gave a process of their own
    final Map<String, String> names;  // of libraries: what it looks for, and which of ours that is
    final boolean wantsExtra;    // it keeps its data in a file beside its APK (Extra)
    final boolean old;           // it uses the system before OpenXR (VrApi)
    final boolean asksBroker;    // its loader is built in and asks Android for the headset's system (Broker)
    final boolean arms;          // one moves by pushing off with the hands in it, as gorillas do
    final boolean shared;        // a Unity game whose code names places in the phone's storage that all apps share
    final boolean complete;      // false when it was added by a version that kept less about it
    final boolean prepared;      // carries its own phone runtime (a copy from the older app)

    private Game(File home, Properties about) {
        this.home = home;
        name = about.getProperty("package");
        label = about.getProperty("label", name);
        screen = about.getProperty("screen");
        application = about.getProperty("application", PLAIN);
        screens = list(about.getProperty("screens", ""));
        services = list(about.getProperty("services", ""));
        helpers = list(about.getProperty("helpers", ""));
        names = new TreeMap<>();
        for (String pair : list(about.getProperty("names", ""))) names.put(pair.substring(0, pair.indexOf('=')), pair.substring(pair.indexOf('=') + 1));
        wantsExtra = Boolean.parseBoolean(about.getProperty("wantsExtra"));
        old = Boolean.parseBoolean(about.getProperty("old"));
        asksBroker = Boolean.parseBoolean(about.getProperty("asksBroker"));
        arms = Boolean.parseBoolean(about.getProperty("arms"));
        shared = Boolean.parseBoolean(about.getProperty("shared"));
        complete = DETAILS.equals(about.getProperty("details"));
        prepared = Boolean.parseBoolean(about.getProperty("prepared"));
    }

    private static List<String> list(String names) { return names.isEmpty() ? Collections.emptyList() : Arrays.asList(names.split(",")); }

    /** All parts of it that Android makes: its application, screens and services. */
    Set<String> all() {
        Set<String> all = new LinkedHashSet<>();
        all.add(application);
        all.add(screen);
        all.addAll(screens);
        all.addAll(services);
        return all;
    }

    File apk() { return new File(home, "game.apk"); }
    /** What a store cut off it for this phone, for a game that comes in several APKs: libraries, pictures, big data. */
    static File parts(File home) { return new File(home, "parts"); }
    List<File> parts() { return within(parts(home)); }
    static List<File> within(File parts) {
        File[] all = parts.listFiles((folder, name) -> name.endsWith(".apk"));
        if (all == null) return Collections.emptyList();
        Arrays.sort(all);
        return Arrays.asList(all);
    }
    /** All that it came as, the base first. */
    List<File> apks() {
        List<File> all = new ArrayList<>();
        all.add(apk());
        all.addAll(parts());
        return all;
    }
    File libraries() { return new File(home, "lib"); }

    // A 32-bit game's are not unpacked: their names are kept.
    boolean has(String library) { return names.containsKey(library) || new File(libraries(), library).exists(); }
    boolean isUnreal() { return has("libUE4.so") || has("libUnreal.so"); }
    /** Made with the edition of Unity for China (2022.3.17f1c1). Its games look at where they lie, and end themselves inside another app. */
    boolean isChinasUnity() {
        try (ZipFile zip = new ZipFile(apk())) {
            for (String name : new String[] {"assets/bin/Data/data.unity3d", "assets/bin/Data/globalgamemanagers"}) {
                ZipEntry entry = zip.getEntry(name);
                if (entry == null) continue;
                byte[] head = new byte[96];
                try (InputStream in = zip.getInputStream(entry)) {
                    for (int at = 0, n; at < head.length && (n = in.read(head, at, head.length - at)) > 0; ) at += n;
                }
                return Pattern.compile("\\d+\\.\\d+\\.\\d+[abfp]\\d+c\\d").matcher(new String(head, StandardCharsets.ISO_8859_1)).find();
            }
        } catch (IOException damaged) {
            // Then something else is wrong with it.
        }
        return false;
    }

    /** Without a library of its own there is no VR in it. */
    boolean isFlat() {
        String[] all = libraries().list();
        return names.isEmpty() && (all == null || all.length == 0);
    }
    /** An Unreal game whose calls for files can be led elsewhere (paths.cpp): a 64-bit one. */
    boolean leadsUnreal() { return isUnreal() && !names.containsKey("libUE4.so") && !names.containsKey("libUnreal.so"); }
    File data() { return new File(home, "data"); }

    /** The library of Frida in it, a tool that gets between a program and the system, which mods are made with; null in most games. It may
     *  have another name, but its settings lie beside it. */
    private File gadget() {
        String[] all = libraries().list();
        if (all == null) return null;
        for (String library : all) if (library.endsWith(".config.so") && has(library.substring(0, library.length() - 10) + ".so"))
            return new File(libraries(), library.substring(0, library.length() - 10) + ".so");
        for (String library : all) if (library.contains("frida")) return new File(libraries(), library);
        return null;
    }
    boolean carriesFrida() { return gadget() != null; }

    /** Which Frida that is, as its library says; "" when it does not. A file of up to 40 MB is read for it. */
    String frida() {
        File gadget = gadget();
        if (gadget == null) return "";
        String best = "";
        int most = 0;
        byte[] part = new byte[1 << 20];
        try (InputStream in = new FileInputStream(gadget)) {
            // Words like "16.7.19" on their own. There are some for other things, which are lower.
            for (int kept = 0, n; (n = in.read(part, kept, part.length - kept)) > 0; ) {
                int end = kept + n;
                for (int at = 0; at + 12 <= end; at++) {
                    if (part[at] != 0 || part[at + 1] != '1' || part[at + 3] != '.') continue;
                    int length = 0;
                    while (length < 11 && part[at + 1 + length] != 0) length++;
                    String word = new String(part, at + 1, length, StandardCharsets.ISO_8859_1);
                    if (!VERSION.matcher(word).matches()) continue;
                    String[] numbers = word.split("\\.");
                    int number = Integer.parseInt(numbers[0]) * 10000 + Integer.parseInt(numbers[1]) * 100 + Integer.parseInt(numbers[2]);
                    if (number <= most) continue;
                    most = number;
                    best = word;
                }
                kept = Math.min(12, end);  // one may lie across
                System.arraycopy(part, end - kept, part, 0, kept);
            }
        } catch (IOException unknown) {
            // Then it is told without.
        }
        return best;
    }
    private static final Pattern VERSION = Pattern.compile("1[2-9]\\.\\d{1,2}\\.\\d{1,2}");

    /** Whether it holds the game up until a program on a computer has found it, as it does unless its settings say otherwise. */
    boolean waitsForComputer() {
        if (!carriesFrida()) return false;
        String says = settings();
        return !says.contains("\"script") && !says.contains("\"resume\"");
    }

    /** Whether the Frida in it is set up to answer in place of Meta's shop: its settings name the library that asks there. That the game has
     *  this library says nothing, most games from the shop do, and a mod for one of them is a mod like any other. */
    boolean answersForShop() { return carriesFrida() && settings().toLowerCase(java.util.Locale.ROOT).contains("ovrplatform"); }

    /** What the Frida in it is told to do, a text beside its library; "" without one. */
    private String settings() {
        File gadget = gadget();
        if (gadget == null) return "";
        String name = gadget.getName();
        try {
            return new String(Files.readAllBytes(new File(libraries(), name.substring(0, name.length() - 3) + ".config.so").toPath()), StandardCharsets.UTF_8);
        } catch (IOException none) {
            return "";
        }
    }

    /** The library that an entry of an APK is, for a processor whose folder begins like this; null for anything else. */
    static String library(String entry, String folder) {
        // lib/<processor>/<library>: Android takes none from deeper down.
        return entry.startsWith(folder) && entry.endsWith(".so") && entry.split("/").length == 3 ? entry.substring(entry.lastIndexOf('/') + 1) : null;
    }

    static File all(File appData) { return new File(appData, "files/games"); }
    private static File selection(File appData) { return new File(appData, "files/selected"); }

    static Game read(File home) {
        Properties about = load(new File(home, "about"));
        return about.getProperty("package") == null || !new File(home, "game.apk").isFile() ? null : new Game(home, about);
    }

    static void write(File home, String name, String label, String screen, String application, List<String> screens, List<String> services, List<String> helpers,
            Map<String, String> names, boolean wantsExtra, boolean old, boolean asksBroker, boolean arms, boolean shared, boolean prepared) throws IOException {
        Properties about = new Properties();
        about.setProperty("package", name);
        about.setProperty("label", label);
        about.setProperty("screen", screen);
        about.setProperty("application", application == null ? PLAIN : application);
        about.setProperty("screens", String.join(",", screens));
        about.setProperty("services", String.join(",", services));
        about.setProperty("helpers", String.join(",", helpers));
        List<String> pairs = new ArrayList<>();
        names.forEach((theirs, ours) -> pairs.add(theirs + "=" + ours));
        about.setProperty("names", String.join(",", pairs));
        about.setProperty("wantsExtra", Boolean.toString(wantsExtra));
        about.setProperty("old", Boolean.toString(old));
        about.setProperty("asksBroker", Boolean.toString(asksBroker));
        about.setProperty("arms", Boolean.toString(arms));
        about.setProperty("shared", Boolean.toString(shared));
        about.setProperty("details", DETAILS);
        about.setProperty("prepared", Boolean.toString(prepared));
        store(new File(home, "about"), about);
    }

    /** The game the next :game process opens. */
    static void select(File appData, Game game) throws IOException {
        Properties p = new Properties();
        p.setProperty("home", game.home.getName());
        store(selection(appData), p);
        store(new File(game.home, "played"), new Properties());
    }

    /** The headset that the player wants it to see, by its number in GameContext; 0 for the one that it is made for. It stays with its saves. */
    int headset() {
        try {
            return Integer.parseInt(load(new File(data(), "headset")).getProperty("number", "0"));
        } catch (NumberFormatException damaged) {
            return 0;
        }
    }
    void setHeadset(int number) throws IOException {
        File note = new File(data(), "headset");
        if (number == 0) {
            note.delete();
            return;
        }
        data().mkdirs();
        Properties p = new Properties();
        p.setProperty("number", Integer.toString(number));
        store(note, p);
    }

    /** When it was last opened, 0 for never. */
    long played() { return new File(home, "played").lastModified(); }

    /** When it was last opened or added. */
    long used() { return Math.max(played(), new File(home, "about").lastModified()); }

    /** For the log and the player. */
    String ready() {
        int files = apks().size();
        return label + " is ready" + (files > 1 ? ", from " + files + " files." : ".");
    }

    /** What its copy here takes, without what it saved. */
    long size() {
        long sum = 0;
        for (File apk : apks()) sum += apk.length();
        File[] all = libraries().listFiles();
        if (all != null) for (File library : all) sum += library.length();
        return sum;
    }

    static Game selected(File appData) {
        String home = load(selection(appData)).getProperty("home");
        return home == null ? null : read(new File(all(appData), home));
    }

    /** All that are here. */
    static List<Game> every(File appData) {
        List<Game> games = new ArrayList<>();
        File[] homes = all(appData).listFiles((folder, name) -> !name.startsWith("."));
        if (homes != null) for (File home : homes) {
            Game game = read(home);
            if (game != null) games.add(game);
        }
        return games;
    }

    /** Android may keep what is written in memory for half a minute. */
    static void sync(FileOutputStream out) throws IOException {
        out.flush();
        out.getFD().sync();
    }

    private static Properties load(File file) {
        Properties p = new Properties();
        try (FileInputStream in = new FileInputStream(file)) {
            p.load(in);
        } catch (IOException ignored) {
            // Nothing there yet.
        }
        return p;
    }

    private static void store(File file, Properties p) throws IOException {
        File whole = new File(file.getPath() + ".new");  // the older one stays until all of this is on the disk
        try (FileOutputStream out = new FileOutputStream(whole)) {
            p.store(out, null);
            sync(out);
        } catch (IOException e) {
            whole.delete();
            throw e;
        }
        if (!whole.renameTo(file)) throw new IOException("the phone's storage cannot be used");
    }
}
