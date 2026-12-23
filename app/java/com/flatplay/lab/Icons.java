package com.flatplay.lab;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;

/** A game's own picture, taken from its APK once and kept beside it. */
final class Icons {
    private static final int SIZE = 256;

    private Icons() {}

    private static File file(File home) { return new File(home, "icon.png"); }

    static void keep(PackageManager packages, ApplicationInfo app, File home) {
        if (app.icon == 0) return;
        try (FileOutputStream out = new FileOutputStream(file(home))) {
            Drawable icon = packages.getApplicationIcon(app);
            Bitmap picture = Bitmap.createBitmap(SIZE, SIZE, Bitmap.Config.ARGB_8888);
            icon.setBounds(0, 0, SIZE, SIZE);
            icon.draw(new Canvas(picture));
            picture.compress(Bitmap.CompressFormat.PNG, 100, out);
        } catch (IOException | RuntimeException e) {
            file(home).delete();  // the library shows its first letter
        }
    }

    /** Null when the game has none. Reads files: not on the main thread. */
    static Bitmap of(Context context, Game game) {
        File file = file(game.home);
        if (!file.exists()) {  // added before pictures were kept
            PackageManager packages = context.getPackageManager();
            PackageInfo about = packages.getPackageArchiveInfo(game.apk().getPath(), 0);
            if (about == null || about.applicationInfo == null) return null;
            about.applicationInfo.sourceDir = about.applicationInfo.publicSourceDir = game.apk().getPath();
            keep(packages, about.applicationInfo, game.home);
        }
        return BitmapFactory.decodeFile(file.getPath());
    }
}
