package android.database.sqlite;

import android.database.CursorWindow;
import android.database.SimpleCursor;

/** Lightweight SQLiteCursor (windowed cursor core). */
public class SQLiteCursor extends SimpleCursor {
    private final SQLiteQuery mQuery;
    private SQLiteCursorDriver mDriver;
    private String mEditTable;
    private CursorWindow mWindow;
    private boolean mFillWindowForwardOnly;

    public SQLiteCursor(SQLiteCursorDriver driver, String editTable, SQLiteQuery query) {
        super(parseColumns(query));
        mDriver = driver;
        mEditTable = editTable;
        mQuery = query;
    }

    private static String[] parseColumns(SQLiteQuery query) {
        if (query != null && query.columns != null) return query.columns;
        return new String[0];
    }

    public void fillRows(String[] columns, java.util.List<Object[]> rows) {
        fill(columns, rows);
    }

    public void setFillWindowForwardOnly(boolean forwardOnly) {
        mFillWindowForwardOnly = forwardOnly;
    }

    public CursorWindow getWindow() { return mWindow; }
    public boolean hasWindow() { return mWindow != null; }
    public void setWindow(CursorWindow window) { mWindow = window; }
    public SQLiteDatabase getDatabase() { return null; }
    public void fillWindow(int position, CursorWindow window) {}
    public boolean onMove(int oldPosition, int newPosition) { return true; }
    public void setSelectionArguments(String[] selectionArgs) {}
    public boolean requery() { return true; }
}
