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
 * Android SQLiteDatabase facade. All database work is delegated to the host
 * Android SQLite engine through {@link VmHostSqlite} (SqliteBridge).
 */
public final class SQLiteDatabase extends SQLiteClosable {
    public static final int CONFLICT_ROLLBACK = 1;
    public static final int CONFLICT_ABORT = 2;
    public static final int CONFLICT_FAIL = 3;
    public static final int CONFLICT_IGNORE = 4;
    public static final int CONFLICT_REPLACE = 5;
    public static final int CONFLICT_NONE = 0;
    public static final int SQLITE_MAX_LIKE_PATTERN_LENGTH = 50000;

    public static final int OPEN_READWRITE = 0x00000000;
    public static final int OPEN_READONLY = 0x00000001;
    public static final int NO_LOCALIZED_COLLATORS = 0x00000010;
    public static final int CREATE_IF_NECESSARY = 0x10000000;
    public static final int ENABLE_WRITE_AHEAD_LOGGING = 0x02000000;

    public interface CursorFactory {
        Cursor newCursor(SQLiteDatabase db, SQLiteCursorDriver masterQuery,
                         String editTable, SQLiteQuery query);
    }

    private final String mPath;
    private long mDbId;
    private final int mFlags;
    private boolean mOpen;
    private boolean mReadOnly;
    private int mMaxSqlCacheSize = 100;
    private boolean mWalEnabled;
    private boolean mForeignKeyConstraintsEnabled;
    private int mTransactionDepth;
    private boolean mTransactionSuccessful;
    private SQLiteTransactionListener mTransactionListener;

    private SQLiteDatabase(String path, long dbId, int flags) {
        mPath = path;
        mDbId = dbId;
        mFlags = flags;
        mOpen = true;
        mReadOnly = (flags & OPEN_READONLY) != 0 && (flags & OPEN_READWRITE) == 0
                && (flags & OPEN_READONLY) != 0;
        if ((flags & OPEN_READONLY) != 0 && (flags & CREATE_IF_NECESSARY) == 0
                && (flags & OPEN_READWRITE) == 0) {
            mReadOnly = true;
        }
        mWalEnabled = (flags & ENABLE_WRITE_AHEAD_LOGGING) != 0;
    }

    private static SQLiteDatabase openInternal(String path, CursorFactory factory, int flags) {
        if (path == null) throw new IllegalArgumentException("path is null");
        boolean wal = (flags & ENABLE_WRITE_AHEAD_LOGGING) != 0;
        int hostFlags = flags & ~ENABLE_WRITE_AHEAD_LOGGING;
        byte[] response = VmHostSqlite.open(path, hostFlags, 2500, wal);
        SqliteBridgeCodec.Reader reader = SqliteBridgeCodec.check(response);
        long dbId = reader.i64();
        return new SQLiteDatabase(path, dbId, flags);
    }

    public static SQLiteDatabase openDatabase(String path, CursorFactory factory, int flags) {
        return openInternal(path, factory, flags);
    }

    public static SQLiteDatabase openDatabase(String path, CursorFactory factory, int flags,
                                              DatabaseErrorHandler errorHandler) {
        try {
            return openInternal(path, factory, flags);
        } catch (RuntimeException e) {
            if (errorHandler != null) {
                // AOSP invokes error handler only for corruption; preserve the
                // original failure for all other opens.
            }
            throw e;
        }
    }

    public static SQLiteDatabase openOrCreateDatabase(File file, CursorFactory factory) {
        String path = file == null ? ":memory:" : file.getPath();
        return openInternal(path, factory, OPEN_READWRITE | CREATE_IF_NECESSARY);
    }

    public static SQLiteDatabase openOrCreateDatabase(String path, CursorFactory factory) {
        return openInternal(path == null ? ":memory:" : path, factory,
                OPEN_READWRITE | CREATE_IF_NECESSARY);
    }

    public static SQLiteDatabase openOrCreateDatabase(String path, CursorFactory factory,
                                                      DatabaseErrorHandler errorHandler) {
        String resolved = path == null ? ":memory:" : path;
        return openDatabase(resolved, factory, OPEN_READWRITE | CREATE_IF_NECESSARY,
                errorHandler);
    }

    public static SQLiteDatabase openOrCreateDatabase(String path, Context context,
                                                      CursorFactory factory,
                                                      DatabaseErrorHandler errorHandler) {
        String resolved = path == null ? ":memory:" : path;
        if (context != null && !resolved.equals(":memory:") && !resolved.startsWith("/")) {
            File file = context.getDatabasePath(resolved);
            if (file != null) resolved = file.getPath();
        }
        return openOrCreateDatabase(resolved, factory, errorHandler);
    }

    public static boolean deleteDatabase(File file) {
        if (file == null) return false;
        String path = file.getPath();
        if (path == null || path.isEmpty()) return false;
        byte[] response = VmHostSqlite.deleteDatabase(path);
        SqliteBridgeCodec.Reader reader = SqliteBridgeCodec.check(response);
        return reader.i32() != 0;
    }

    public String getPath() { return mPath; }
    public boolean isOpen() { return mOpen && mDbId != 0; }
    public boolean isReadOnly() { return mReadOnly || (mFlags & OPEN_READONLY) != 0; }

    @Override
    protected void onAllReferencesReleased() {
        if (!mOpen) return;
        mOpen = false;
        long id = mDbId;
        mDbId = 0;
        if (id != 0) {
            SqliteBridgeCodec.Writer writer = new SqliteBridgeCodec.Writer();
            writer.i64(id);
            try {
                SqliteBridgeCodec.check(
                        VmHostSqlite.request(SqliteBridgeCodec.OP_CLOSE, id, writer.toByteArray()));
            } catch (RuntimeException ignored) {
            }
        }
        mTransactionDepth = 0;
        mTransactionSuccessful = false;
        mTransactionListener = null;
    }

    public void close(SQLiteDatabase.CursorFactory factory) { close(); }

    private SqliteBridgeCodec.Reader send(int op, SqliteBridgeCodec.Writer writer) {
        if (!isOpen()) {
            throw new IllegalStateException("attempt to re-open an already-closed object: SQLiteDatabase: "
                    + mPath);
        }
        return SqliteBridgeCodec.check(
                VmHostSqlite.request(op, mDbId, writer == null ? new byte[0] : writer.toByteArray()));
    }

    private SqliteBridgeCodec.Writer baseWriter() {
        SqliteBridgeCodec.Writer writer = new SqliteBridgeCodec.Writer();
        writer.i64(mDbId);
        return writer;
    }

    public int getVersion() {
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_GET_VERSION, baseWriter());
        return reader.i32();
    }

    public void setVersion(int version) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.i32(version);
        send(SqliteBridgeCodec.OP_SET_VERSION, writer);
    }

    public void setMaxSqlCacheSize(int cacheSize) {
        if (cacheSize >= 0) mMaxSqlCacheSize = cacheSize;
    }

    public int getMaxSqlCacheSize() { return mMaxSqlCacheSize; }

    public boolean enableWriteAheadLogging() {
        if (isReadOnly()) return false;
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.i32(1);
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_SET_WAL, writer);
        boolean ok = reader.i32() != 0;
        if (ok) mWalEnabled = true;
        return ok;
    }

    public void disableWriteAheadLogging() {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.i32(0);
        send(SqliteBridgeCodec.OP_SET_WAL, writer);
        mWalEnabled = false;
    }

    public boolean isWriteAheadLoggingEnabled() { return mWalEnabled; }

    void setWriteAheadLoggingEnabledCompat(boolean enabled) {
        if (mWalEnabled == enabled) return;
        if (enabled) {
            if (isOpen()) enableWriteAheadLogging();
            else mWalEnabled = true;
        } else {
            if (isOpen()) disableWriteAheadLogging();
            else mWalEnabled = false;
        }
    }

    public void setForeignKeyConstraintsEnabled(boolean enable) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.i32(enable ? 1 : 0);
        send(SqliteBridgeCodec.OP_SET_FOREIGN_KEYS, writer);
        mForeignKeyConstraintsEnabled = enable;
    }

    public boolean isForeignKeyConstraintsEnabled() { return mForeignKeyConstraintsEnabled; }
    public void setLocale(java.util.Locale locale) {}

    public long getMaximumSize() {
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_GET_MAXIMUM_SIZE, baseWriter());
        return reader.i64();
    }

    public long setMaximumSize(long numBytes) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.i64(numBytes);
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_SET_MAXIMUM_SIZE, writer);
        return reader.i64();
    }

    public long getPageSize() {
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_GET_PAGE_SIZE, baseWriter());
        return reader.i64();
    }

    public void setPageSize(long numBytes) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.i64(numBytes);
        send(SqliteBridgeCodec.OP_SET_PAGE_SIZE, writer);
    }

    public boolean isDatabaseIntegrityOk() {
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_INTEGRITY_OK, baseWriter());
        return reader.i32() != 0;
    }

    public boolean isDbLockedByCurrentThread() { return false; }

    public boolean yieldIfContendedSafely() {
        if (inTransaction()) {
            throw new IllegalStateException("Cannot perform this operation because "
                    + "there is a current transaction.");
        }
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_YIELD, baseWriter());
        return reader.i32() != 0;
    }

    public boolean yieldIfContendedSafely(long sleepAfterYieldDelay) {
        return yieldIfContendedSafely();
    }

    public List<?> getAttachedDbs() { return new ArrayList<String>(); }

    public void execSQL(String sql) {
        if (sql == null) throw new SQLiteException("null sql");
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(null);
        send(SqliteBridgeCodec.OP_EXEC_SQL, writer);
    }

    public void execSQL(String sql, Object[] bindArgs) {
        if (sql == null) throw new SQLiteException("null sql");
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(bindArgs);
        send(SqliteBridgeCodec.OP_EXEC_SQL, writer);
    }

    public SQLiteStatement compileStatement(String sql) {
        return new SQLiteStatement(this, sql == null ? "" : sql, null);
    }

    public void beginTransaction() { beginTransactionInternal(false, null); }

    public void beginTransactionNonExclusive() { beginTransactionInternal(true, null); }

    public void beginTransactionWithListener(SQLiteTransactionListener listener) {
        beginTransactionInternal(false, listener);
    }

    public void beginTransactionWithListenerNonExclusive(SQLiteTransactionListener listener) {
        beginTransactionInternal(true, listener);
    }

    private void beginTransactionInternal(boolean nonExclusive,
                                          SQLiteTransactionListener listener) {
        boolean outer = mTransactionDepth == 0;
        if (outer) {
            // 与 Android SQLiteDatabase 语义一致：嵌套事务只做计数，只有
            // 最外层 begin/end 才真正开启/提交宿主事务。此前每次 begin 都
            // 下发 OP_BEGIN 而只有最外层下发 END，宿主嵌套深度无法归零，
            // close() 时连接仍 in use 并长期持锁。
            SqliteBridgeCodec.Writer writer = baseWriter();
            writer.i32(nonExclusive ? 1 : 0);
            send(SqliteBridgeCodec.OP_BEGIN, writer);
        }
        mTransactionDepth++;
        if (outer) {
            mTransactionSuccessful = false;
            mTransactionListener = listener;
            if (listener != null) listener.onBegin();
        }
    }

    public void setTransactionSuccessful() {
        if (mTransactionDepth <= 0) {
            throw new IllegalStateException("Cannot perform this operation because "
                    + "there is no current transaction.");
        }
        mTransactionSuccessful = true;
    }

    public void endTransaction() {
        if (mTransactionDepth <= 0) {
            throw new IllegalStateException("Cannot perform this operation because "
                    + "there is no current transaction.");
        }
        mTransactionDepth--;
        if (mTransactionDepth > 0) return;
        boolean successful = mTransactionSuccessful;
        SQLiteTransactionListener listener = mTransactionListener;
        mTransactionSuccessful = false;
        mTransactionListener = null;
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.i32(successful ? 1 : 0);
        try {
            send(SqliteBridgeCodec.OP_END_TRANSACTION, writer);
        } catch (RuntimeException e) {
            if (listener != null) listener.onRollback();
            throw e;
        }
        if (listener != null) {
            if (successful) listener.onCommit();
            else listener.onRollback();
        }
    }

    public boolean inTransaction() { return mTransactionDepth > 0; }

    public Cursor rawQuery(String sql, String[] selectionArgs) {
        return rawQueryWithFactory(null, sql, selectionArgs, null);
    }

    public Cursor rawQuery(String sql, String[] selectionArgs,
                           CancellationSignal cancellationSignal) {
        return rawQueryWithFactory(null, sql, selectionArgs, null, cancellationSignal);
    }

    public Cursor rawQueryWithFactory(CursorFactory cursorFactory, String sql,
                                      String[] selectionArgs, String editTable) {
        return rawQueryWithFactory(cursorFactory, sql, selectionArgs, editTable, null);
    }

    public Cursor rawQueryWithFactory(CursorFactory cursorFactory, String sql,
                                      String[] selectionArgs, String editTable,
                                      CancellationSignal cancellationSignal) {
        SQLiteQuery query = new SQLiteQuery(this, sql, selectionArgs == null ? null : (Object[]) selectionArgs);
        String table = findEditTable(editTable == null ? "" : editTable);
        Cursor cursor = null;
        if (cursorFactory != null) {
            cursor = cursorFactory.newCursor(this, null, table, query);
        }
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(query.getBindArgs());
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_QUERY, writer);
        int columnCount = reader.i32();
        String[] columns = new String[columnCount];
        for (int i = 0; i < columnCount; i++) columns[i] = reader.utf8();
        int rowCount = reader.i32();
        List<Object[]> rows = new ArrayList<>(rowCount > 0 ? rowCount : 0);
        for (int r = 0; r < rowCount; r++) {
            Object[] row = new Object[columnCount];
            for (int c = 0; c < columnCount; c++) row[c] = reader.value();
            rows.add(row);
        }
        query.columns = columns;
        query.rows = rows;

        if (cursor != null) {
            if (cursor instanceof SQLiteCursor) {
                ((SQLiteCursor) cursor).fillRows(columns, rows);
            } else if (cursor instanceof SimpleCursor) {
                ((SimpleCursor) cursor).fill(columns, rows);
            }
            return cursor;
        }
        SQLiteCursor defaultCursor = new SQLiteCursor(null, table, query);
        defaultCursor.fillRows(columns, rows);
        return defaultCursor;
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
        StringBuilder sql = new StringBuilder("SELECT ");
        if (distinct) sql.append("DISTINCT ");
        if (columns == null || columns.length == 0) {
            sql.append("*");
        } else {
            for (int i = 0; i < columns.length; i++) {
                if (i > 0) sql.append(", ");
                sql.append(columns[i]);
            }
        }
        sql.append(" FROM ").append(table);
        if (selection != null && selection.length() > 0) {
            sql.append(" WHERE ").append(selection);
        }
        if (groupBy != null && groupBy.length() > 0) {
            sql.append(" GROUP BY ").append(groupBy);
        }
        if (having != null && having.length() > 0) {
            sql.append(" HAVING ").append(having);
        }
        if (orderBy != null && orderBy.length() > 0) {
            sql.append(" ORDER BY ").append(orderBy);
        }
        if (limit != null && limit.length() > 0) {
            sql.append(" LIMIT ").append(limit);
        }
        return rawQueryWithFactory(cursorFactory, sql.toString(), selectionArgs,
                findEditTable(table), signal);
    }

    public long insert(String table, String nullColumnHack, ContentValues values) {
        try {
            return insertWithOnConflict(table, nullColumnHack, values, CONFLICT_NONE);
        } catch (SQLiteException e) {
            return -1L;
        }
    }

    public long insertOrThrow(String table, String nullColumnHack, ContentValues values) {
        return insertWithOnConflict(table, nullColumnHack, values, CONFLICT_NONE);
    }

    public long insertWithOnConflict(String table, String nullColumnHack,
                                     ContentValues initialValues, int conflictAlgorithm) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(table);
        writer.utf8(nullColumnHack);
        writer.contentValues(initialValues);
        writer.i32(conflictAlgorithm);
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_INSERT, writer);
        return reader.i64();
    }

    public long replace(String table, String nullColumnHack, ContentValues initialValues) {
        try {
            return insertWithOnConflict(table, nullColumnHack, initialValues,
                    CONFLICT_REPLACE);
        } catch (SQLiteException e) {
            return -1L;
        }
    }

    public long replaceOrThrow(String table, String nullColumnHack,
                               ContentValues initialValues) {
        return insertWithOnConflict(table, nullColumnHack, initialValues, CONFLICT_REPLACE);
    }

    public int update(String table, ContentValues values, String whereClause,
                      String[] whereArgs) {
        return updateWithOnConflict(table, values, whereClause, whereArgs, CONFLICT_NONE);
    }

    public int updateWithOnConflict(String table, ContentValues values, String whereClause,
                                    String[] whereArgs, int conflictAlgorithm) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(table);
        writer.contentValues(values);
        writer.utf8(whereClause);
        writer.values(whereArgs);
        writer.i32(conflictAlgorithm);
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_UPDATE, writer);
        return reader.i32();
    }

    public int delete(String table, String whereClause, String[] whereArgs) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(table);
        writer.utf8(whereClause);
        writer.values(whereArgs);
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_DELETE, writer);
        return reader.i32();
    }

    // ---- package-private statement helpers ----
    void executeStatement(String sql, Object[] bindArgs) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(bindArgs);
        send(SqliteBridgeCodec.OP_STATEMENT_EXEC, writer);
    }

    long executeInsertStatement(String sql, Object[] bindArgs) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(bindArgs);
        SqliteBridgeCodec.Reader reader = send(SqliteBridgeCodec.OP_STATEMENT_INSERT, writer);
        return reader.i64();
    }

    int executeUpdateDeleteStatement(String sql, Object[] bindArgs) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(bindArgs);
        SqliteBridgeCodec.Reader reader =
                send(SqliteBridgeCodec.OP_STATEMENT_UPDATE_DELETE, writer);
        return reader.i32();
    }

    long simpleQueryForLongStatement(String sql, Object[] bindArgs) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(bindArgs);
        SqliteBridgeCodec.Reader reader =
                send(SqliteBridgeCodec.OP_STATEMENT_QUERY_LONG, writer);
        return reader.i64();
    }

    String simpleQueryForStringStatement(String sql, Object[] bindArgs) {
        SqliteBridgeCodec.Writer writer = baseWriter();
        writer.utf8(sql);
        writer.values(bindArgs);
        SqliteBridgeCodec.Reader reader =
                send(SqliteBridgeCodec.OP_STATEMENT_QUERY_STRING, writer);
        return reader.utf8();
    }

    public static String findEditTable(String tables) {
        if (tables == null) return null;
        String text = tables.trim();
        if (text.isEmpty()) return text;
        int space = text.indexOf(' ');
        int comma = text.indexOf(',');
        int end = text.length();
        if (space >= 0 && space < end) end = space;
        if (comma >= 0 && comma < end) end = comma;
        return text.substring(0, end).trim();
    }

    public interface SQLiteTransactionListener {
        void onBegin();
        void onCommit();
        void onRollback();
    }
}