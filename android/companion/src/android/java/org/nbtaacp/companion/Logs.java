package org.nbtaacp.companion;

import android.content.*;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.*;

/** One read-only resource. Only the chosen share recipient gets a temporary URI grant. */
public final class Logs extends ContentProvider {
    static final Uri URI = Uri.parse("content://org.nbtaacp.companion.logs/diagnostics.zip");
    static File file(Context context) { return new File(context.getCacheDir(), "diagnostics.zip"); }
    public boolean onCreate() { return true; }
    public String getType(Uri uri) { return "application/zip"; }
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!URI.equals(uri) || !"r".equals(mode)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(file(getContext()), ParcelFileDescriptor.MODE_READ_ONLY);
    }
    public Cursor query(Uri uri, String[] columns, String selection, String[] args, String sort) {
        if (!URI.equals(uri)) return null;
        File log = file(getContext());
        MatrixCursor rows = new MatrixCursor(new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE});
        rows.addRow(new Object[]{log.getName(), log.length()});
        return rows;
    }
    public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }
    public int delete(Uri uri, String where, String[] args) { throw new UnsupportedOperationException(); }
    public int update(Uri uri, ContentValues values, String where, String[] args) { throw new UnsupportedOperationException(); }
}
