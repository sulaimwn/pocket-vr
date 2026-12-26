package com.flatplay.lab;

import android.system.ErrnoException;
import android.system.Os;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Collection;
import java.util.Map;
import java.util.TreeMap;

/**
 * Libraries of ours that a game looks for by other names. They stand as links in
 * the folder with the game's own libraries, made anew when this app has moved.
 * A 32-bit game has such a name for each library of its own: Android opens the
 * stand-in, which has the translator run the real one.
 */
final class Names {
    static final String LOADER = "libopenxr_loader.so", OLD = "libvrapi.so", ABSENT = "libabsent.so",
            TRANSLATED = "libventure_a32_stub.so", TRANSLATOR = "libventure_a32.so";
    /** Of the headset itself, which newer games are linked with. Ours is put there for these alone: others look whether it is there. */
    static final String SYSTEM = "libhzos.meta.so", NO_SYSTEM = "libhzos_absent.so";

    private Names() {}

    /** Ours take the place of the game's own ways to a headset, the new and the old. */
    static boolean isOurs(String library) { return library.equals(OLD) || library.startsWith("libopenxr_loader") && library.endsWith(".so"); }

    /** Which other names the game with these libraries needs, and what stands behind them. */
    static Map<String, String> of(Collection<String> libraries, boolean translated) {
        Map<String, String> names = new TreeMap<>();
        if (translated) {
            for (String library : libraries) if (!isOurs(library)) names.put(library, TRANSLATED);
            return names;
        }
        // Unity's plug-in opens the loader by its place, beside itself. Ports for several
        // headsets carry one for each of them, and choose by the maker.
        for (String library : libraries) if (isOurs(library)) names.put(library, library.equals(OLD) ? OLD : LOADER);
        // These stop a game that runs without a part of the headset's own system.
        if (libraries.contains("libgodot_ovrmobile.so") && !libraries.contains("libOVRMrcLib.so")) names.put("libOVRMrcLib.so", ABSENT);
        if (libraries.contains("libovravatarloader.so")) names.put("libovravatarloader.so", ABSENT);
        if (libraries.contains("libInteractionSdk.so")) names.put("libossdk.oculus.so", ABSENT);  // others go without
        return names;
    }

    /** Whether one of the libraries in this folder does not load without `library`. */
    static boolean isNeeded(File folder, String library) {
        File[] all = folder.listFiles((home, name) -> name.endsWith(".so"));
        if (all != null) for (File one : all) try (RandomAccessFile in = new RandomAccessFile(one, "r")) {
            if (needs(in, library)) return true;
        } catch (IOException | RuntimeException strange) {
            // Android will say what is wrong with it.
        }
        return false;
    }

    // What a 64-bit library asks Android for by name (DT_NEEDED).
    private static boolean needs(RandomAccessFile in, String library) throws IOException {
        ByteBuffer head = read(in, 0, 64);
        if (head.getInt(0) != 0x464c457f || head.get(4) != 2) return false;
        int count = head.getShort(56) & 0xffff, size = head.getShort(54) & 0xffff;
        ByteBuffer parts = read(in, head.getLong(32), count * size), list = null;
        for (int i = 0; i < count; i++) if (parts.getInt(i * size) == 2) list = read(in, parts.getLong(i * size + 8), (int) parts.getLong(i * size + 32));
        if (list == null) return false;
        long words = 0, length = 0;
        for (int at = 0; at + 16 <= list.limit() && list.getLong(at) != 0; at += 16) {
            if (list.getLong(at) == 5) words = list.getLong(at + 8);
            if (list.getLong(at) == 10) length = list.getLong(at + 8);
        }
        long place = -1;  // in the file, of what Android will have in memory there
        for (int i = 0; i < count; i++) {
            long from = parts.getLong(i * size + 16);
            if (parts.getInt(i * size) == 1 && words >= from && words < from + parts.getLong(i * size + 32)) place = words - from + parts.getLong(i * size + 8);
        }
        if (place < 0 || length <= 0 || length > 64 << 20) return false;
        byte[] wanted = (library + "\0").getBytes(StandardCharsets.US_ASCII);
        for (int at = 0; at + 16 <= list.limit() && list.getLong(at) != 0; at += 16) {
            if (list.getLong(at) != 1 || list.getLong(at + 8) + wanted.length > length) continue;
            if (Arrays.equals(read(in, place + list.getLong(at + 8), wanted.length).array(), wanted)) return true;
        }
        return false;
    }

    private static ByteBuffer read(RandomAccessFile in, long at, int size) throws IOException {
        byte[] all = new byte[size];
        in.seek(at);
        in.readFully(all);
        return ByteBuffer.wrap(all).order(ByteOrder.LITTLE_ENDIAN);
    }

    private static void copy(File from, File to) {
        if (to.length() == from.length() && to.lastModified() >= from.lastModified()) return;
        to.delete();
        try (FileInputStream in = new FileInputStream(from); FileOutputStream out = new FileOutputStream(to)) {
            Importer.copy(in, out, null);
        } catch (IOException e) {
            Report.failure("the game's library " + to.getName() + " cannot be stood in for", e);
        }
        to.setReadOnly();
    }

    static void link(Game game, String ours) {
        for (Map.Entry<String, String> name : game.names.entrySet()) {
            File link = new File(game.libraries(), name.getKey());
            String target = new File(ours, name.getValue()).getPath();
            if (name.getValue().equals(TRANSLATED)) {  // it knows by its own place which it stands for
                copy(new File(target), link);
                continue;
            }
            try {
                if (target.equals(Os.readlink(link.getPath()))) continue;
            } catch (ErrnoException none) {
                // There is none yet, or the game's own file.
            }
            link.delete();
            try {
                Os.symlink(target, link.getPath());
            } catch (ErrnoException e) {
                Report.failure("the game's library " + link.getName() + " cannot be stood in for", e);
            }
        }
    }
}
