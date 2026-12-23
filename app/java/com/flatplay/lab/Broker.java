package com.flatplay.lab;

import android.content.ContentProvider;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.Settings;

import java.io.FileNotFoundException;

/**
 * Some games have Khronos' OpenXR loader built in. It asks Android for the headset's
 * system through a provider of a fixed name (the "runtime broker"). An app that has
 * one would answer every app on the phone, so this one is only in the game's own
 * process: it stands before the way to all other providers and passes the rest on.
 */
final class Broker extends ContentProvider {
    static final String NAME = "org.khronos.openxr.runtime_broker";
    private static final String SYSTEMS = "org.khronos.openxr.system_runtime_broker";

    private static ContentResolver over;
    private final ContentResolver real;
    private final String app, libraries;

    private Broker(ContentResolver real, String app, String libraries) {
        this.real = real;
        this.app = app;
        this.libraries = libraries;
    }

    static synchronized ContentResolver over(Context context) {
        if (over != null) return over;
        ContentResolver real = context.getContentResolver();
        // These find their providers through the first one that asks, and keep them.
        Settings.Secure.getString(real, Settings.Secure.ANDROID_ID);
        Settings.Global.getString(real, Settings.Global.AIRPLANE_MODE_ON);
        Settings.System.getString(real, Settings.System.SCREEN_BRIGHTNESS);
        return over = ContentResolver.wrap(new Broker(real, context.getPackageName(), context.getApplicationInfo().nativeLibraryDir));
    }

    /** Whether a call that is running came straight from native code, as the loader's do. */
    static boolean asksFromNative() {
        for (StackTraceElement frame : new Throwable().getStackTrace()) {
            String type = frame.getClassName();
            if (type.startsWith("com.flatplay.lab.") || type.equals("android.content.ContextWrapper")) continue;
            return frame.isNativeMethod();
        }
        return true;
    }

    @Override public Cursor query(Uri uri, String[] columns, String where, String[] with, String order) {
        if (!NAME.equals(uri.getAuthority()) && !SYSTEMS.equals(uri.getAuthority())) return real.query(uri, columns, where, with, order);
        // openxr/1/abi/<processor>/runtimes/active, and /0 from older loaders. Of the layers there are none.
        MatrixCursor answer = new MatrixCursor(new String[] {"package_name", "native_lib_dir", "so_filename", "has_functions"});
        if (uri.getPath() != null && uri.getPath().contains("/runtimes/active")) answer.addRow(new Object[] {app, libraries, Names.LOADER, 0});
        Report.step("the game asked for the headset's system" + (answer.getCount() == 0 ? ": " + uri.getPath() : ""));
        return answer;
    }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri uri) { return real.getType(uri); }
    @Override public Uri insert(Uri uri, ContentValues values) { return real.insert(uri, values); }
    @Override public int delete(Uri uri, String where, String[] with) { return real.delete(uri, where, with); }
    @Override public int update(Uri uri, ContentValues values, String where, String[] with) { return real.update(uri, values, where, with); }
    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException { return real.openFileDescriptor(uri, mode); }
}
