package com.flatplay.lab;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;

/** Lends the report, and nothing else, to the app the player sends it with. */
public final class ReportProvider extends ContentProvider {
    static final Uri REPORT = Uri.parse("content://com.flatplay.lab.report/pocket-vr-report.txt");

    static File file(Context context) { return new File(context.getCacheDir(), "pocket-vr-report.txt"); }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri uri) { return "text/plain"; }
    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!REPORT.equals(uri) || !mode.equals("r")) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(file(getContext()), ParcelFileDescriptor.MODE_READ_ONLY);
    }
    @Override public Cursor query(Uri uri, String[] wanted, String where, String[] values, String order) {
        MatrixCursor about = new MatrixCursor(new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE});
        if (REPORT.equals(uri)) about.addRow(new Object[] {"pocket-vr-report.txt", file(getContext()).length()});
        return about;
    }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String where, String[] values) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String where, String[] with) { return 0; }
}
