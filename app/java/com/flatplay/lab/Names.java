package com.flatplay.lab;

import android.system.ErrnoException;
import android.system.Os;

import java.io.File;
import java.util.Collection;
import java.util.Map;
import java.util.TreeMap;

/**
 * Libraries of ours that a game looks for by other names. They stand as links in
 * the folder with the game's own libraries, made anew when this app has moved.
 */
final class Names {
    static final String LOADER = "libopenxr_loader.so", OLD = "libvrapi.so", NO_CAMERA = "libno_camera.so";

    private Names() {}

    /** Ours take the place of the game's own ways to a headset, the new and the old. */
    static boolean isOurs(String library) { return library.equals(OLD) || library.startsWith("libopenxr_loader") && library.endsWith(".so"); }

    /** Which other names the game with these libraries needs, and what stands behind them. */
    static Map<String, String> of(Collection<String> libraries) {
        Map<String, String> names = new TreeMap<>();
        // Ports for several headsets carry one of these for each, and choose by the maker.
        for (String library : libraries) if (isOurs(library) && !library.equals(OLD) && !library.equals(LOADER)) names.put(library, LOADER);
        if (libraries.contains("libgodot_ovrmobile.so") && !libraries.contains("libOVRMrcLib.so")) names.put("libOVRMrcLib.so", NO_CAMERA);
        return names;
    }

    static void link(Game game, String ours) {
        for (Map.Entry<String, String> name : game.names.entrySet()) {
            File link = new File(game.libraries(), name.getKey());
            String target = new File(ours, name.getValue()).getPath();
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
