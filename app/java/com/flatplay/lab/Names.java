package com.flatplay.lab;

import android.system.ErrnoException;
import android.system.Os;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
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
        for (String user : new String[] {"libInteractionSdk.so", "libovravatar2.so", "libovrbody.so"})
            if (libraries.contains(user)) names.put("libossdk.oculus.so", ABSENT);
        return names;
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
