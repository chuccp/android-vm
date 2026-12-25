package android.database;

import android.content.ContentResolver;
import android.net.Uri;
import android.os.Bundle;
import java.util.List;

/**
 * Guest 侧 android.database.AbstractCursor（AOSP 公开面补齐）。
 *
 * <p>承载游标通用位置/列名/观察者语义；子类只需要实现 getCount 与取值方法。
 */
public abstract class AbstractCursor implements CrossProcessCursor {
    protected int mPos = -1;
    private boolean mClosed;
    private Bundle mExtras;

    protected AbstractCursor() {}

    public int getPosition() { return mPos; }
    public final boolean move(int offset) { return moveToPosition(mPos + offset); }
    public final boolean moveToFirst() { return moveToPosition(0); }
    public final boolean moveToLast() { return moveToPosition(getCount() - 1); }
    public final boolean moveToNext() { return moveToPosition(mPos + 1); }
    public final boolean moveToPrevious() { return moveToPosition(mPos - 1); }
    public final boolean isFirst() { return getCount() > 0 && mPos == 0; }
    public final boolean isLast() { return getCount() > 0 && mPos == getCount() - 1; }
    public final boolean isBeforeFirst() { return getCount() == 0 ? mPos == -1 : mPos < 0; }
    public final boolean isAfterLast() { return getCount() == 0 ? mPos == 0 : mPos >= getCount(); }

    public boolean moveToPosition(int position) {
        int count = getCount();
        if (position >= count) {
            mPos = count;
            return false;
        }
        if (position < 0) {
            mPos = -1;
            return false;
        }
        int old = mPos;
        mPos = position;
        return onMove(old, position);
    }

    public boolean onMove(int oldPosition, int newPosition) { return true; }

    public int getColumnIndex(String columnName) {
        if (columnName == null) return -1;
        String[] names = getColumnNames();
        if (names == null) return -1;
        for (int i = 0; i < names.length; i++) {
            if (columnName.equals(names[i])) return i;
        }
        return -1;
    }

    public int getColumnIndexOrThrow(String columnName) {
        int idx = getColumnIndex(columnName);
        if (idx < 0) throw new IllegalArgumentException("column '" + columnName + "' does not exist");
        return idx;
    }

    public String getColumnName(int columnIndex) {
        String[] names = getColumnNames();
        return names != null && columnIndex >= 0 && columnIndex < names.length ? names[columnIndex] : null;
    }

    public int getColumnCount() {
        String[] names = getColumnNames();
        return names == null ? 0 : names.length;
    }

    public void copyStringToBuffer(int columnIndex, CharArrayBuffer buffer) {
        String s = getString(columnIndex);
        if (buffer != null) buffer.data = s == null ? null : s.toCharArray();
    }

    public byte[] getBlob(int columnIndex) { return null; }
    public String getString(int columnIndex) { return null; }
    public short getShort(int columnIndex) { return 0; }
    public int getInt(int columnIndex) { return 0; }
    public long getLong(int columnIndex) { return 0L; }
    public float getFloat(int columnIndex) { return 0f; }
    public double getDouble(int columnIndex) { return 0d; }
    public int getType(int columnIndex) { return Cursor.FIELD_TYPE_NULL; }
    public boolean isNull(int columnIndex) { return true; }

    public void deactivate() {}
    public boolean requery() { return true; }
    public void close() { mClosed = true; }
    public boolean isClosed() { return mClosed; }
    public boolean getWantsAllOnMoveCalls() { return false; }

    public void registerContentObserver(ContentObserver observer) {}
    public void unregisterContentObserver(ContentObserver observer) {}
    public void registerDataSetObserver(DataSetObserver observer) {}
    public void unregisterDataSetObserver(DataSetObserver observer) {}

    public void setNotificationUri(ContentResolver cr, Uri uri) {}
    public void setNotificationUri(ContentResolver cr, Uri uri, int userHandle) {}
    public void setNotificationUris(ContentResolver cr, List<Uri> uris) {}
    public Uri getNotificationUri() { return null; }
    public List<Uri> getNotificationUris() { return null; }

    public void setExtras(Bundle extras) { mExtras = extras; }
    public Bundle getExtras() { return mExtras; }
    public Bundle respond(Bundle extras) { return null; }

    @Override public CursorWindow getWindow() { return null; }
    @Override public void fillWindow(int position, CursorWindow window) {}
}
