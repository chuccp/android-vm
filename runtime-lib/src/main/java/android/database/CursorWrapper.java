package android.database;

import android.content.ContentResolver;
import android.net.Uri;
import android.os.Bundle;
import java.util.List;

public class CursorWrapper implements Cursor {
    protected Cursor mCursor;
    public CursorWrapper(Cursor cursor) { mCursor = cursor; }
    public Cursor getWrappedCursor() { return mCursor; }
    public void close() { if (mCursor != null) mCursor.close(); }
    public boolean isClosed() { return mCursor != null && mCursor.isClosed(); }
    public int getCount() { return mCursor == null ? 0 : mCursor.getCount(); }
    public int getPosition() { return mCursor == null ? -1 : mCursor.getPosition(); }
    public boolean move(int offset) { return mCursor != null && mCursor.move(offset); }
    public boolean moveToPosition(int position) { return mCursor != null && mCursor.moveToPosition(position); }
    public boolean moveToFirst() { return mCursor != null && mCursor.moveToFirst(); }
    public boolean moveToLast() { return mCursor != null && mCursor.moveToLast(); }
    public boolean moveToNext() { return mCursor != null && mCursor.moveToNext(); }
    public boolean moveToPrevious() { return mCursor != null && mCursor.moveToPrevious(); }
    public boolean isFirst() { return mCursor != null && mCursor.isFirst(); }
    public boolean isLast() { return mCursor != null && mCursor.isLast(); }
    public boolean isBeforeFirst() { return mCursor == null || mCursor.isBeforeFirst(); }
    public boolean isAfterLast() { return mCursor == null || mCursor.isAfterLast(); }
    public int getColumnIndex(String columnName) { return mCursor == null ? -1 : mCursor.getColumnIndex(columnName); }
    public int getColumnIndexOrThrow(String columnName) { return mCursor.getColumnIndexOrThrow(columnName); }
    public String getColumnName(int columnIndex) { return mCursor == null ? null : mCursor.getColumnName(columnIndex); }
    public String[] getColumnNames() { return mCursor == null ? new String[0] : mCursor.getColumnNames(); }
    public int getColumnCount() { return mCursor == null ? 0 : mCursor.getColumnCount(); }
    public byte[] getBlob(int columnIndex) { return mCursor == null ? null : mCursor.getBlob(columnIndex); }
    public String getString(int columnIndex) { return mCursor == null ? null : mCursor.getString(columnIndex); }
    public void copyStringToBuffer(int columnIndex, CharArrayBuffer buffer) { if (mCursor != null) mCursor.copyStringToBuffer(columnIndex, buffer); }
    public short getShort(int columnIndex) { return mCursor == null ? 0 : mCursor.getShort(columnIndex); }
    public int getInt(int columnIndex) { return mCursor == null ? 0 : mCursor.getInt(columnIndex); }
    public long getLong(int columnIndex) { return mCursor == null ? 0 : mCursor.getLong(columnIndex); }
    public float getFloat(int columnIndex) { return mCursor == null ? 0 : mCursor.getFloat(columnIndex); }
    public double getDouble(int columnIndex) { return mCursor == null ? 0 : mCursor.getDouble(columnIndex); }
    public int getType(int columnIndex) { return mCursor == null ? 0 : mCursor.getType(columnIndex); }
    public boolean isNull(int columnIndex) { return mCursor == null || mCursor.isNull(columnIndex); }
    public void deactivate() { if (mCursor != null) mCursor.deactivate(); }
    public boolean requery() { return mCursor != null && mCursor.requery(); }
    public void registerContentObserver(ContentObserver observer) { if (mCursor != null) mCursor.registerContentObserver(observer); }
    public void unregisterContentObserver(ContentObserver observer) { if (mCursor != null) mCursor.unregisterContentObserver(observer); }
    public void registerDataSetObserver(DataSetObserver observer) { if (mCursor != null) mCursor.registerDataSetObserver(observer); }
    public void unregisterDataSetObserver(DataSetObserver observer) { if (mCursor != null) mCursor.unregisterDataSetObserver(observer); }
    public void setNotificationUri(ContentResolver cr, Uri uri) { if (mCursor != null) mCursor.setNotificationUri(cr, uri); }
    public void setNotificationUris(ContentResolver cr, List<Uri> uris) { if (mCursor != null) mCursor.setNotificationUris(cr, uris); }
    public Uri getNotificationUri() { return mCursor == null ? null : mCursor.getNotificationUri(); }
    public List<Uri> getNotificationUris() { return mCursor == null ? null : mCursor.getNotificationUris(); }
    public boolean getWantsAllOnMoveCalls() { return mCursor == null || mCursor.getWantsAllOnMoveCalls(); }
    public void setExtras(Bundle extras) { if (mCursor != null) mCursor.setExtras(extras); }
    public Bundle getExtras() { return mCursor == null ? null : mCursor.getExtras(); }
    public Bundle respond(Bundle extras) { return mCursor == null ? null : mCursor.respond(extras); }
}
