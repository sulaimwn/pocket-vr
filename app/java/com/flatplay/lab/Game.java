package com.flatplay.lab;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.Properties;

/**
 * One imported game: an unchanged copy of its APK, its libraries unpacked, and
 * a folder of its own for what it saves. Uses only java.* so that GameFactory
 * can read it before there is an application.
 */
final class Game {
    static final String PROCESS = ":game";

    final File home;             // <app data>/files/games/<package>
    final String name;           // the game's package
    final String label;
    final String screen;         // the activity it starts with
    final String starter;        // its own application class, which is not run yet; null for none
    final boolean prepared;      // carries its own phone runtime (a copy from the older app)

    private Game(File home, Properties about) {
        this.home = home;
        name = about.getProperty("package");
        label = about.getProperty("label", name);
        screen = about.getProperty("screen");
        starter = about.getProperty("starter");
        prepared = Boolean.parseBoolean(about.getProperty("prepared"));
    }

    File apk() { return new File(home, "game.apk"); }
    File libraries() { return new File(home, "lib"); }
    File data() { return new File(home, "data"); }

    static File all(File appData) { return new File(appData, "files/games"); }
    private static File selection(File appData) { return new File(appData, "files/selected"); }

    static Game read(File home) {
        Properties about = load(new File(home, "about"));
        return about.getProperty("package") == null || !new File(home, "game.apk").isFile() ? null : new Game(home, about);
    }

    static void write(File home, String name, String label, String screen, String starter, boolean prepared) throws IOException {
        Properties about = new Properties();
        about.setProperty("package", name);
        about.setProperty("label", label);
        about.setProperty("screen", screen);
        if (starter != null) about.setProperty("starter", starter);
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

    /** When it was last opened, 0 for never. */
    long played() { return new File(home, "played").lastModified(); }

    /** When it was last opened or added. */
    long used() { return Math.max(played(), new File(home, "about").lastModified()); }

    /** What its copy here takes, without what it saved. */
    long size() {
        long sum = apk().length();
        File[] all = libraries().listFiles();
        if (all != null) for (File library : all) sum += library.length();
        return sum;
    }

    static Game selected(File appData) {
        String home = load(selection(appData)).getProperty("home");
        return home == null ? null : read(new File(all(appData), home));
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
        try (FileOutputStream out = new FileOutputStream(file)) {
            p.store(out, null);
            sync(out);
        }
    }
}
