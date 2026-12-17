package android.database;

import android.content.ContentResolver;
import android.database.ContentObserver;
import android.net.Uri;
import android.os.Bundle;
import java.util.ArrayList;
import java.util.List;

/** Lightweight in-memory Cursor used by the runtime-lib SQLite compatibility layer. */
public class SimpleCursor implements Cursor {
    private String[] mColumns;
    private final List<Object[]> mRows = new ArrayList<>();
    private int mPos = -1;
    private boolean mClosed;

    public SimpleCursor() {
        this(new String[0]);
    }

    public SimpleCursor(String[] columns) {
        mColumns = columns == null ? new String[0] : columns;
    }

    public void addRow(Object[] values) {
        mRows.add(values == null ? new Object[mColumns.length] : values);
    }

    /** Replaces this cursor's columns and rows (runtime-lib SQLite query result). */
    public void fill(String[] columns, List<Object[]> rows) {
        mColumns = columns == null ? new String[0] : columns;
        mRows.clear();
        if (rows != null) {
            for (Object[] row : rows) {
                mRows.add(row == null ? new Object[mColumns.length] : row);
            }
        }
        mPos = -1;
    }

    public void close() { mClosed = true; }
    public int getCount() { return mRows.size(); }
    public int getPosition() { return mPos; }

    public boolean move(int offset) {
        return moveToPosition(mPos + offset);
    }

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
        mPos = position;
        return true;
    }

    public boolean moveToFirst() { return moveToPosition(0); }
    public boolean moveToLast() { return moveToPosition(getCount() - 1); }
    public boolean moveToNext() { return moveToPosition(mPos + 1); }
    public boolean moveToPrevious() { return moveToPosition(mPos - 1); }
    public boolean isFirst() { return getCount() > 0 && mPos == 0; }
    public boolean isLast() { return getCount() > 0 && mPos == getCount() - 1; }
    public boolean isBeforeFirst() { return getCount() == 0 ? mPos == -1 : mPos < 0; }
    public boolean isAfterLast() { return getCount() == 0 ? mPos == 0 : mPos >= getCount(); }

    public int getColumnIndex(String columnName) {
        if (columnName == null) return -1;
        for (int i = 0; i < mColumns.length; i++) {
            if (columnName.equals(mColumns[i])) return i;
        }
        return -1;
    }

    public int getColumnIndexOrThrow(String columnName) {
        int idx = getColumnIndex(columnName);
        if (idx < 0) throw new IllegalArgumentException("column '" + columnName + "' does not exist");
        return idx;
    }

    public String getColumnName(int columnIndex) {
        return columnIndex >= 0 && columnIndex < mColumns.length ? mColumns[columnIndex] : null;
    }

    public String[] getColumnNames() {
        String[] out = new String[mColumns.length];
        System.arraycopy(mColumns, 0, out, 0, mColumns.length);
        return out;
    }

    public int getColumnCount() { return mColumns.length; }

    private Object value(int columnIndex) {
        if (mPos < 0 || mPos >= mRows.size()) throw new IllegalStateException("cursor position " + mPos);
        Object[] row = mRows.get(mPos);
        if (columnIndex < 0 || columnIndex >= row.length) return null;
        return row[columnIndex];
    }

    public byte[] getBlob(int columnIndex) {
        Object v = value(columnIndex);
        if (v == null) return null;
        if (v instanceof byte[]) return (byte[]) v;
        return String.valueOf(v).getBytes();
    }

    public String getString(int columnIndex) {
        Object v = value(columnIndex);
        return v == null ? null : String.valueOf(v);
    }

    public void copyStringToBuffer(int columnIndex, CharArrayBuffer buffer) {
        String s = getString(columnIndex);
        if (buffer != null) buffer.data = s == null ? null : s.toCharArray();
    }

    private long asLong(int columnIndex) {
        Object v = value(columnIndex);
        if (v == null) return 0L;
        if (v instanceof Number) return ((Number) v).longValue();
        try { return Long.parseLong(String.valueOf(v)); } catch (Throwable t) { return 0L; }
    }

    private double asDouble(int columnIndex) {
        Object v = value(columnIndex);
        if (v == null) return 0.0;
        if (v instanceof Number) return ((Number) v).doubleValue();
        try { return Double.parseDouble(String.valueOf(v)); } catch (Throwable t) { return 0.0; }
    }

    public short getShort(int columnIndex) { return (short) asLong(columnIndex); }
    public int getInt(int columnIndex) { return (int) asLong(columnIndex); }
    public long getLong(int columnIndex) { return asLong(columnIndex); }
    public float getFloat(int columnIndex) { return (float) asDouble(columnIndex); }
    public double getDouble(int columnIndex) { return asDouble(columnIndex); }

    public int getType(int columnIndex) {
        Object v = value(columnIndex);
        if (v == null) return FIELD_TYPE_NULL;
        if (v instanceof byte[]) return FIELD_TYPE_BLOB;
        if (v instanceof Float || v instanceof Double) return FIELD_TYPE_FLOAT;
        if (v instanceof Number) return FIELD_TYPE_INTEGER;
        return FIELD_TYPE_STRING;
    }

    public boolean isNull(int columnIndex) { return value(columnIndex) == null; }
    public void deactivate() {}
    public boolean requery() { return true; }
    public boolean isClosed() { return mClosed; }
    public void registerContentObserver(ContentObserver observer) {}
    public void unregisterContentObserver(ContentObserver observer) {}
    public void registerDataSetObserver(DataSetObserver observer) {}
    public void unregisterDataSetObserver(DataSetObserver observer) {}
    public void setNotificationUri(ContentResolver cr, Uri uri) {}
    public void setNotificationUris(ContentResolver cr, List<Uri> uris) {}
    public Uri getNotificationUri() { return null; }
    public List<Uri> getNotificationUris() { return null; }
    public boolean getWantsAllOnMoveCalls() { return false; }
    public void setExtras(Bundle extras) {}
    public Bundle getExtras() { return null; }
    public Bundle respond(Bundle extras) { return null; }
    public void setNotificationUri(ContentResolver cr, Uri uri, int userHandle) {}
}
