package android.database.sqlite;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.DatabaseErrorHandler;
import android.database.SimpleCursor;
import android.os.CancellationSignal;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * Runtime-lib SQLiteDatabase compatibility layer for apps running on DexVM.
 *
 * <p>This currently implements the public Android surface (open/close, version,
 * transactions, execSQL, query/rawQuery and CRUD calls) with a lightweight
 * in-memory cursor. It is sufficient for SQLiteOpenHelper lifecycle and app
 * startup paths, and provides the hook point for a real SQLite engine later.
 */
public final class SQLiteDatabase {
    public static final int CONFLICT_ROLLBACK = 1;
    public static final int CONFLICT_ABORT = 2;
    public static final int CONFLICT_FAIL = 3;
    public static final int CONFLICT_IGNORE = 4;
    public static final int CONFLICT_REPLACE = 5;
    public static final int CONFLICT_NONE = 0;
    public static final int SQLITE_MAX_LIKE_PATTERN_LENGTH = 50000;

    public interface CursorFactory {
        Cursor newCursor(SQLiteDatabase db, SQLiteCursorDriver masterQuery,
                         String editTable, SQLiteQuery query);
    }

    private final String mPath;
    private boolean mOpen = true;
    private int mVersion;
    private int mMaxSqlCacheSize = 100;
    private boolean mWalEnabled;
    private boolean mForeignKeyConstraintsEnabled;
    private int mTransactionDepth;

    private SQLiteDatabase(String path) {
        mPath = path == null ? ":memory:" : path;
    }

    public static SQLiteDatabase openDatabase(String path, CursorFactory factory, int flags) {
        return new SQLiteDatabase(path);
    }

    public static SQLiteDatabase openDatabase(String path, CursorFactory factory, int flags,
                                              DatabaseErrorHandler errorHandler) {
        return new SQLiteDatabase(path);
    }

    public static SQLiteDatabase openOrCreateDatabase(File file, CursorFactory factory) {
        return new SQLiteDatabase(file == null ? ":memory:" : file.getPath());
    }

    public static SQLiteDatabase openOrCreateDatabase(String path, CursorFactory factory) {
        return new SQLiteDatabase(path);
    }

    public static SQLiteDatabase openOrCreateDatabase(String path, CursorFactory factory,
                                                      DatabaseErrorHandler errorHandler) {
        return new SQLiteDatabase(path);
    }

    static SQLiteDatabase openOrCreateDatabase(String path, Context context,
                                               CursorFactory factory,
                                               DatabaseErrorHandler errorHandler) {
        return new SQLiteDatabase(path);
    }

    public static boolean deleteDatabase(File file) {
        if (file == null) return false;
        return file.delete() || !file.exists();
    }

    public String getPath() { return mPath; }
    public boolean isOpen() { return mOpen; }
    public boolean isReadOnly() { return false; }

    public void close() { mOpen = false; }
    public void close(SQLiteDatabase.CursorFactory factory) { close(); }

    public int getVersion() { return mVersion; }
    public void setVersion(int version) { mVersion = version; }

    public void setMaxSqlCacheSize(int cacheSize) {
        if (cacheSize >= 0) mMaxSqlCacheSize = cacheSize;
    }

    public int getMaxSqlCacheSize() { return mMaxSqlCacheSize; }

    public boolean enableWriteAheadLogging() { mWalEnabled = true; return true; }
    public void disableWriteAheadLogging() { mWalEnabled = false; }
    public boolean isWriteAheadLoggingEnabled() { return mWalEnabled; }
    void setWriteAheadLoggingEnabledCompat(boolean enabled) { mWalEnabled = enabled; }

    public void setForeignKeyConstraintsEnabled(boolean enable) {
        mForeignKeyConstraintsEnabled = enable;
    }

    public boolean isForeignKeyConstraintsEnabled() { return mForeignKeyConstraintsEnabled; }
    public void setLocale(java.util.Locale locale) {}
    public long getMaximumSize() { return Long.MAX_VALUE; }
    public long setMaximumSize(long numBytes) { return numBytes; }
    public long getPageSize() { return 4096L; }
    public void setPageSize(long numBytes) {}
    public boolean isDatabaseIntegrityOk() { return true; }
    public boolean isDbLockedByCurrentThread() { return false; }
    public boolean yieldIfContendedSafely() { return false; }
    public boolean yieldIfContendedSafely(long sleepAfterYieldDelay) { return false; }
    public List<?> getAttachedDbs() { return new ArrayList<String>(); }

    public void execSQL(String sql) {
        if (sql == null) throw new SQLiteException("null sql");
    }

    public void execSQL(String sql, Object[] bindArgs) {
        if (sql == null) throw new SQLiteException("null sql");
    }

    public SQLiteStatement compileStatement(String sql) {
        return new SQLiteStatement(sql == null ? "" : sql, null);
    }

    public void beginTransaction() { mTransactionDepth++; }
    public void beginTransactionNonExclusive() { mTransactionDepth++; }
    public void beginTransactionWithListener(SQLiteTransactionListener listener) {
        mTransactionDepth++;
    }
    public void beginTransactionWithListenerNonExclusive(SQLiteTransactionListener listener) {
        mTransactionDepth++;
    }
    public void endTransaction() { if (mTransactionDepth > 0) mTransactionDepth--; }
    public void setTransactionSuccessful() {}
    public boolean inTransaction() { return mTransactionDepth > 0; }

    public Cursor rawQuery(String sql, String[] selectionArgs) {
        return rawQueryWithFactory(null, sql, selectionArgs, null);
    }

    public Cursor rawQuery(String sql, String[] selectionArgs, CancellationSignal cancellationSignal) {
        return rawQueryWithFactory(null, sql, selectionArgs, null, cancellationSignal);
    }

    public Cursor rawQueryWithFactory(CursorFactory cursorFactory, String sql,
                                      String[] selectionArgs, String editTable) {
        return rawQueryWithFactory(cursorFactory, sql, selectionArgs, editTable, null);
    }

    public Cursor rawQueryWithFactory(CursorFactory cursorFactory, String sql,
                                      String[] selectionArgs, String editTable,
                                      CancellationSignal cancellationSignal) {
        String[] columns = new String[0];
        if (sql != null) {
            int s = sql.indexOf("select ");
            if (s < 0) s = sql.indexOf("SELECT ");
            if (s >= 0) {
                int start = s + 7;
                int from = sql.indexOf(" from ", start);
                if (from < 0) from = sql.indexOf(" FROM ", start);
                String part = from > start ? sql.substring(start, from) : sql.substring(start).trim();
                String[] raw = part.split(",");
                columns = new String[raw.length];
                for (int i = 0; i < raw.length; i++) {
                    String c = raw[i].trim();
                    int as = c.lastIndexOf(" as ");
                    if (as < 0) as = c.lastIndexOf(" AS ");
                    if (as >= 0) c = c.substring(as + 4).trim();
                    int dot = c.lastIndexOf('.');
                    if (dot >= 0 && !c.endsWith("*")) c = c.substring(dot + 1);
                    c = c.replace("`", "").replace("\"", "");
                    columns[i] = c;
                }
            }
        }
        SQLiteQuery query = new SQLiteQuery(sql, selectionArgs);
        if (cursorFactory != null) {
            Cursor c = cursorFactory.newCursor(this, null, editTable, query);
            if (c != null) return c;
        }
        return new SimpleCursor(columns);
    }

    public Cursor query(String table, String[] columns, String selection,
                        String[] selectionArgs, String groupBy, String having,
                        String orderBy) {
        return query(false, table, columns, selection, selectionArgs, groupBy, having,
                orderBy, null);
    }

    public Cursor query(String table, String[] columns, String selection,
                        String[] selectionArgs, String groupBy, String having,
                        String orderBy, String limit) {
        return query(false, table, columns, selection, selectionArgs, groupBy, having,
                orderBy, limit);
    }

    public Cursor query(boolean distinct, String table, String[] columns, String selection,
                        String[] selectionArgs, String groupBy, String having,
                        String orderBy, String limit) {
        return queryWithFactory(null, distinct, table, columns, selection, selectionArgs,
                groupBy, having, orderBy, limit, null);
    }

    public Cursor queryWithFactory(CursorFactory cursorFactory, boolean distinct,
                                   String table, String[] columns, String selection,
                                   String[] selectionArgs, String groupBy, String having,
                                   String orderBy, String limit, CancellationSignal signal) {
        return new SimpleCursor(columns);
    }

    public long insert(String table, String nullColumnHack, ContentValues values) {
        return 1L;
    }

    public long insertOrThrow(String table, String nullColumnHack, ContentValues values) {
        return 1L;
    }

    public long insertWithOnConflict(String table, String nullColumnHack,
                                     ContentValues initialValues, int conflictAlgorithm) {
        return 1L;
    }

    public long replace(String table, String nullColumnHack, ContentValues initialValues) {
        return 1L;
    }

    public long replaceOrThrow(String table, String nullColumnHack, ContentValues initialValues) {
        return 1L;
    }

    public int update(String table, ContentValues values, String whereClause, String[] whereArgs) {
        return 1;
    }

    public int updateWithOnConflict(String table, ContentValues values, String whereClause,
                                    String[] whereArgs, int conflictAlgorithm) {
        return 1;
    }

    public int delete(String table, String whereClause, String[] whereArgs) {
        return 1;
    }

    public static String findEditTable(String tables) { return tables; }

    public interface SQLiteTransactionListener {
        void onBegin();
        void onCommit();
        void onRollback();
    }
}
