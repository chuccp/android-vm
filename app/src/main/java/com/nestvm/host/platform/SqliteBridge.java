package com.nestvm.host.platform;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.runtime.BridgePump;

import android.content.ContentValues;
import android.database.Cursor;
import android.database.sqlite.SQLiteConstraintException;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteDatabaseLockedException;
import android.database.sqlite.SQLiteException;
import android.database.sqlite.SQLiteFullException;
import android.database.sqlite.SQLiteStatement;
import android.util.Log;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Host SQLite bridge: guest {@code android.database.sqlite.SQLiteDatabase}
 * requests are executed against the host Android SQLite engine.
 *
 * <p>Requests are routed by guest-thread lane. Each lane owns one worker Java
 * thread and its own SQLiteDatabase connections, preserving Android's
 * transaction/connection thread affinity while allowing multiple guest threads
 * to use SQLite concurrently.
 */
public final class SqliteBridge {
    private static final String TAG = "NestVmSqlite";

    static final int OP_OPEN = 1;
    static final int OP_CLOSE = 2;
    static final int OP_EXEC_SQL = 3;
    static final int OP_INSERT = 4;
    static final int OP_UPDATE = 5;
    static final int OP_DELETE = 6;
    static final int OP_QUERY = 7;
    static final int OP_STATEMENT_EXEC = 8;
    static final int OP_STATEMENT_INSERT = 9;
    static final int OP_STATEMENT_UPDATE_DELETE = 10;
    static final int OP_STATEMENT_QUERY_LONG = 11;
    static final int OP_STATEMENT_QUERY_STRING = 12;
    static final int OP_BEGIN = 13;
    static final int OP_END_TRANSACTION = 14;
    static final int OP_GET_VERSION = 15;
    static final int OP_SET_VERSION = 16;
    static final int OP_SET_WAL = 17;
    static final int OP_SET_FOREIGN_KEYS = 18;
    static final int OP_DELETE_DATABASE = 19;
    static final int OP_INTEGRITY_OK = 20;
    static final int OP_YIELD = 21;
    static final int OP_GET_MAXIMUM_SIZE = 22;
    static final int OP_SET_MAXIMUM_SIZE = 23;
    static final int OP_GET_PAGE_SIZE = 24;
    static final int OP_SET_PAGE_SIZE = 25;
    static final int OP_RESET_SESSION = 26;
    static final int OP_LANE_SHUTDOWN = -100;

    // Cursor.FIELD_TYPE_* values are the wire value type tags.
    static final int VAL_NULL = 0;
    static final int VAL_INTEGER = 1;
    static final int VAL_FLOAT = 2;
    static final int VAL_STRING = 3;
    static final int VAL_BLOB = 4;

    private static final int OPEN_READONLY = 1;
    private static final int OPEN_READWRITE = 0;
    private static final int CREATE_IF_NECESSARY = 0x10000000;
    private static final int ENABLE_WRITE_AHEAD_LOGGING = 0x02000000;

    private static final AtomicLong NEXT_DB_ID = new AtomicLong(1);
    private static final ConcurrentHashMap<Long, OpenParams> OPEN_PARAMS =
            new ConcurrentHashMap<>();
    private static final Object LANES_LOCK = new Object();
    private static final ConcurrentHashMap<Long, Lane> LANES = new ConcurrentHashMap<>();
    private static final ConcurrentHashMap<Long, Lane> DB_LANES = new ConcurrentHashMap<>();
    private static final ConcurrentHashMap<String, Object> OPEN_LOCKS = new ConcurrentHashMap<>();
    private static boolean sStarted;

    private SqliteBridge() {
    }

    public static synchronized void start() {
        if (sStarted) return;
        sStarted = true;
        BridgePump.start("nestvm-sqlite-dispatch", NativeBridge::nativeSqliteTake,
                SqliteBridge::onRequest);
    }

    private static final class OpenParams {
        final String hostPath;
        final int flags;
        final int busyTimeoutMs;
        final boolean wal;

        OpenParams(String hostPath, int flags, int busyTimeoutMs, boolean wal) {
            this.hostPath = hostPath;
            this.flags = flags;
            this.busyTimeoutMs = busyTimeoutMs;
            this.wal = wal;
        }
    }

    private static final class Job {
        final long id;
        final int op;
        final byte[] payload;
        final long dbId;

        Job(long id, int op, byte[] payload, long dbId) {
            this.id = id;
            this.op = op;
            this.payload = payload;
            this.dbId = dbId;
        }
    }

    private static final class Lane {
        final long laneId;
        final long ownerDbId;  // >= 0: dedicated lane for one guest SQLiteDatabase
        final BlockingQueue<Job> queue = new LinkedBlockingQueue<>();
        final Map<Long, SQLiteDatabase> dbs = new HashMap<>();
        final Thread thread;

        Lane(long laneId, long ownerDbId) {
            this.laneId = laneId;
            this.ownerDbId = ownerDbId;
            String name = ownerDbId >= 0 ? "nestvm-sqlite-db" + ownerDbId
                    : "nestvm-sqlite-" + laneId;
            this.thread = new Thread(this::run, name);
            this.thread.setDaemon(true);
            this.thread.start();
        }

        void run() {
            for (;;) {
                Job job;
                try {
                    job = queue.poll(60, TimeUnit.SECONDS);
                } catch (InterruptedException e) {
                    break;
                }
                if (job == null) {
                    synchronized (LANES_LOCK) {
                        if (queue.isEmpty()) {
                            if (ownerDbId >= 0) DB_LANES.remove(ownerDbId, this);
                            else LANES.remove(laneId, this);
                            closeAll();
                            return;
                        }
                        continue;
                    }
                }
                if (job.op == OP_LANE_SHUTDOWN) {
                    closeAll();
                    return;
                }
                byte[] response;
                try {
                    response = handle(job.dbId, job.op, job.payload);
                } catch (Throwable t) {
                    Log.w(TAG, "op " + job.op + " failed: " + t);
                    response = error(t);
                }
                if (job.op == OP_CLOSE) {
                    synchronized (LANES_LOCK) {
                        if (ownerDbId >= 0) DB_LANES.remove(ownerDbId, this);
                    }
                }
                NativeBridge.nativeSqliteComplete(job.id, response);
            }
            closeAll();
        }

        private void closeAll() {
            for (Map.Entry<Long, SQLiteDatabase> e : dbs.entrySet()) {
                OPEN_PARAMS.remove(e.getKey());
                closeDatabase(e.getValue());
            }
            dbs.clear();
        }

        void shutdownNow() {
            queue.clear();
            queue.offer(new Job(-1, OP_LANE_SHUTDOWN, new byte[0], -1));
            thread.interrupt();
            try {
                thread.join(1500);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
            // 若 lane 执行 SQLite 长调用未及时退出，也先把已登记的连接关掉。
            closeAll();
        }

        SQLiteDatabase dbFor(long dbId) {
            SQLiteDatabase existing = dbs.get(dbId);
            if (existing != null && existing.isOpen()) return existing;
            OpenParams params = OPEN_PARAMS.get(dbId);
            if (params == null) {
                throw new IllegalStateException("SQLiteDatabase is closed");
            }
            SQLiteDatabase opened = openHostDatabase(params.hostPath, params.flags,
                    params.busyTimeoutMs, params.wal);
            dbs.put(dbId, opened);
            return opened;
        }

        private byte[] handle(long jobDbId, int op, byte[] payload) {
            In in = new In(payload);
            switch (op) {
                case OP_OPEN: {
                    String guestPath = in.utf8();
                    String hostPath = in.utf8();
                    int flags = in.i32();
                    int busyMs = in.i32();
                    boolean wal = in.i32() != 0;
                    long dbId = jobDbId;
                    SQLiteDatabase db = openHostDatabase(hostPath, flags, busyMs, wal);
                    OPEN_PARAMS.put(dbId, new OpenParams(hostPath, flags, busyMs, wal));
                    dbs.put(dbId, db);
                    Out out = Out.ok();
                    out.i64(dbId);
                    return out.toByteArray();
                }
                case OP_CLOSE: {
                    long dbId = in.i64();
                    OPEN_PARAMS.remove(dbId);
                    closeDatabase(dbs.remove(dbId));
                    return Out.ok().toByteArray();
                }
                case OP_DELETE_DATABASE: {
                    String hostPath = in.utf8();
                    boolean ok = false;
                    if (hostPath != null && !hostPath.equals(":memory:")) {
                        ok = SQLiteDatabase.deleteDatabase(new File(hostPath));
                    }
                    Out out = Out.ok();
                    out.i32(ok ? 1 : 0);
                    return out.toByteArray();
                }
                case OP_EXEC_SQL: {
                    long dbId = in.i64();
                    String sql = in.utf8();
                    Object[] args = in.values();
                    SQLiteDatabase db = dbFor(dbId);
                    if (args == null || args.length == 0) {
                        db.execSQL(sql);
                    } else {
                        db.execSQL(sql, args);
                    }
                    return Out.ok().toByteArray();
                }
                case OP_INSERT: {
                    long dbId = in.i64();
                    String table = in.utf8();
                    String nullColumnHack = in.utf8();
                    ContentValues values = in.contentValues();
                    int conflict = in.i32();
                    SQLiteDatabase db = dbFor(dbId);
                    long rowId = db.insertWithOnConflict(table, nullColumnHack, values, conflict);
                    Out out = Out.ok();
                    out.i64(rowId);
                    return out.toByteArray();
                }
                case OP_UPDATE: {
                    long dbId = in.i64();
                    String table = in.utf8();
                    ContentValues values = in.contentValues();
                    String where = in.utf8();
                    Object[] args = in.values();
                    int conflict = in.i32();
                    SQLiteDatabase db = dbFor(dbId);
                    int rows = db.updateWithOnConflict(table, values, where,
                            toStringArray(args), conflict);
                    Out out = Out.ok();
                    out.i32(rows);
                    return out.toByteArray();
                }
                case OP_DELETE: {
                    long dbId = in.i64();
                    String table = in.utf8();
                    String where = in.utf8();
                    Object[] args = in.values();
                    SQLiteDatabase db = dbFor(dbId);
                    int rows = db.delete(table, where, toStringArray(args));
                    Out out = Out.ok();
                    out.i32(rows);
                    return out.toByteArray();
                }
                case OP_QUERY: {
                    long dbId = in.i64();
                    String sql = in.utf8();
                    Object[] args = in.values();
                    SQLiteDatabase db = dbFor(dbId);
                    String[] selectionArgs = toStringArray(args);
                    Cursor cursor = db.rawQuery(sql,
                            selectionArgs == null || selectionArgs.length == 0 ? null : selectionArgs);
                    try {
                        String[] columns = cursor.getColumnNames();
                        Out out = Out.ok();
                        out.i32(columns.length);
                        for (String column : columns) out.utf8(column);
                        int count = cursor.getCount();
                        out.i32(count);
                        int rows = 0;
                        while (cursor.moveToNext()) {
                            for (int i = 0; i < columns.length; i++) {
                                encodeCursorValue(out, cursor, i);
                            }
                            rows++;
                        }
                        if (rows != count) {
                            // Count mismatch should not happen for read-only queries; keep
                            // the encoded rows authoritative for the guest cursor.
                        }
                        return out.toByteArray();
                    } finally {
                        cursor.close();
                    }
                }
                case OP_STATEMENT_EXEC:
                case OP_STATEMENT_INSERT:
                case OP_STATEMENT_UPDATE_DELETE:
                case OP_STATEMENT_QUERY_LONG:
                case OP_STATEMENT_QUERY_STRING: {
                    long dbId = in.i64();
                    String sql = in.utf8();
                    Object[] args = in.values();
                    SQLiteDatabase db = dbFor(dbId);
                    SQLiteStatement statement = db.compileStatement(sql);
                    try {
                        bindArgs(statement, args);
                        Out out = Out.ok();
                        if (op == OP_STATEMENT_EXEC) {
                            statement.execute();
                        } else if (op == OP_STATEMENT_INSERT) {
                            out.i64(statement.executeInsert());
                        } else if (op == OP_STATEMENT_UPDATE_DELETE) {
                            out.i32(statement.executeUpdateDelete());
                        } else if (op == OP_STATEMENT_QUERY_LONG) {
                            out.i64(statement.simpleQueryForLong());
                        } else {
                            out.utf8(statement.simpleQueryForString());
                        }
                        return out.toByteArray();
                    } finally {
                        statement.close();
                    }
                }
                case OP_BEGIN: {
                    long dbId = in.i64();
                    boolean nonExclusive = in.i32() != 0;
                    SQLiteDatabase db = dbFor(dbId);
                    if (nonExclusive) db.beginTransactionNonExclusive();
                    else db.beginTransaction();
                    return Out.ok().toByteArray();
                }
                case OP_END_TRANSACTION: {
                    long dbId = in.i64();
                    boolean successful = in.i32() != 0;
                    SQLiteDatabase db = dbFor(dbId);
                    if (successful) db.setTransactionSuccessful();
                    db.endTransaction();
                    return Out.ok().toByteArray();
                }
                case OP_GET_VERSION: {
                    long dbId = in.i64();
                    Out out = Out.ok();
                    out.i32(dbFor(dbId).getVersion());
                    return out.toByteArray();
                }
                case OP_SET_VERSION: {
                    long dbId = in.i64();
                    int version = in.i32();
                    dbFor(dbId).setVersion(version);
                    return Out.ok().toByteArray();
                }
                case OP_SET_WAL: {
                    long dbId = in.i64();
                    boolean enabled = in.i32() != 0;
                    SQLiteDatabase db = dbFor(dbId);
                    boolean ok = true;
                    if (enabled) ok = db.enableWriteAheadLogging();
                    else db.disableWriteAheadLogging();
                    Out out = Out.ok();
                    out.i32(ok ? 1 : 0);
                    return out.toByteArray();
                }
                case OP_SET_FOREIGN_KEYS: {
                    long dbId = in.i64();
                    boolean enabled = in.i32() != 0;
                    dbFor(dbId).setForeignKeyConstraintsEnabled(enabled);
                    return Out.ok().toByteArray();
                }
                case OP_INTEGRITY_OK: {
                    long dbId = in.i64();
                    Out out = Out.ok();
                    out.i32(dbFor(dbId).isDatabaseIntegrityOk() ? 1 : 0);
                    return out.toByteArray();
                }
                case OP_YIELD: {
                    long dbId = in.i64();
                    Out out = Out.ok();
                    out.i32(dbFor(dbId).yieldIfContendedSafely() ? 1 : 0);
                    return out.toByteArray();
                }
                case OP_GET_MAXIMUM_SIZE: {
                    long dbId = in.i64();
                    Out out = Out.ok();
                    out.i64(dbFor(dbId).getMaximumSize());
                    return out.toByteArray();
                }
                case OP_SET_MAXIMUM_SIZE: {
                    long dbId = in.i64();
                    long size = in.i64();
                    Out out = Out.ok();
                    out.i64(dbFor(dbId).setMaximumSize(size));
                    return out.toByteArray();
                }
                case OP_GET_PAGE_SIZE: {
                    long dbId = in.i64();
                    Out out = Out.ok();
                    out.i64(dbFor(dbId).getPageSize());
                    return out.toByteArray();
                }
                case OP_SET_PAGE_SIZE: {
                    long dbId = in.i64();
                    long size = in.i64();
                    dbFor(dbId).setPageSize(size);
                    return Out.ok().toByteArray();
                }
                default:
                    throw new IllegalArgumentException("unknown SQLite bridge op " + op);
            }
        }
    }

    private static void resetAllLanes() {
        java.util.Set<Lane> snapshot = new java.util.HashSet<>();
        synchronized (LANES_LOCK) {
            snapshot.addAll(DB_LANES.values());
            snapshot.addAll(LANES.values());
            DB_LANES.clear();
            LANES.clear();
            OPEN_PARAMS.clear();
        }
        for (Lane lane : snapshot) {
            if (lane != null) lane.shutdownNow();
        }
    }

    private static void onRequest(byte[] request) {
        try {
            In header = new In(request);
            long id = header.i64();
            long laneId = header.i64();
            int op = header.i32();
            int payloadLen = header.i32();
            byte[] payload = header.bytesExact(payloadLen);
            if (op == OP_RESET_SESSION) {
                resetAllLanes();
                NativeBridge.nativeSqliteComplete(id, Out.ok().toByteArray());
                return;
            }
            // Android SQLiteDatabase 的语义是：一个 SQLiteDatabase 对象的
            // 连接池/事务由内部串行化，close() 后连接全部释放。桥接层按
            // guest 线程分 lane 会在多线程共享同一 SQLiteDatabase 时为每个
            // lane 各开一条宿主连接，close 只关掉当前 lane 的连接，残留连接
            // 持有锁导致后续 open 的 PRAGMA journal_mode 永久 SQLITE_BUSY。
            // 因此每个 guest SQLiteDatabase（dbId）固定归属一个宿主 lane，
            // 该对象的所有操作（含 close）都在同一线程执行。
            synchronized (LANES_LOCK) {
                Lane lane;
                long jobDbId = 0;
                if (op == OP_OPEN) {
                    jobDbId = NEXT_DB_ID.getAndIncrement();
                    lane = new Lane(jobDbId, jobDbId);
                    DB_LANES.put(jobDbId, lane);
                } else if (op != OP_DELETE_DATABASE && payload.length >= 8) {
                    long dbId = readI64(payload, 0);
                    Lane dbLane = DB_LANES.get(dbId);
                    if (dbLane != null) {
                        dbLane.queue.offer(new Job(id, op, payload, dbId));
                        return;
                    }
                    lane = LANES.computeIfAbsent(laneId, k -> new Lane(k, -1));
                } else {
                    lane = LANES.computeIfAbsent(laneId, k -> new Lane(k, -1));
                }
                lane.queue.offer(new Job(id, op, payload, jobDbId));
            }
        } catch (Throwable t) {
            Log.w(TAG, "dispatch failed", t);
        }
    }

    private static long readI64(byte[] data, int offset) {
        long v = 0;
        for (int i = 0; i < 8; i++) {
            v |= (long) (data[offset + i] & 0xff) << (i * 8);
        }
        return v;
    }

    private static SQLiteDatabase openHostDatabase(String hostPath, int flags,
                                                   int busyTimeoutMs, boolean wal) {
        int hostFlags = flags & ~ENABLE_WRITE_AHEAD_LOGGING;
        boolean memory = hostPath == null || hostPath.equals(":memory:");
        if (memory) {
            SQLiteDatabase db = SQLiteDatabase.create(null);
            if (busyTimeoutMs > 0) {
                try {
                    db.execSQL("PRAGMA busy_timeout=" + busyTimeoutMs);
                } catch (Throwable ignored) {
                }
            }
            return db;
        }
        Object openLock = OPEN_LOCKS.computeIfAbsent(hostPath, k -> new Object());
        synchronized (openLock) {
            File file = new File(hostPath);
            File parent = file.getParentFile();
            if (parent != null && !parent.exists()) parent.mkdirs();
            SQLiteDatabase db = null;
            RuntimeException last = null;
            // Android SQLite open 自身会执行 PRAGMA journal_mode 等初始化；
            // 多个 guest 线程/连接并发打开同一数据库文件时可能互相撞锁
            // （SQLITE_BUSY）。官方 SQLiteDatabase 由连接池串行化打开；
            // 这里按路径串行并在 BUSY 时短暂退避重试。
            for (int attempt = 0; attempt < 6; attempt++) {
                try {
                    db = SQLiteDatabase.openDatabase(hostPath, null, hostFlags);
                    break;
                } catch (SQLiteDatabaseLockedException e) {
                    last = e;
                } catch (SQLiteException e) {
                    if (!isBusyOrLocked(e)) throw e;
                    last = e;
                }
                try {
                    Thread.sleep(25L * (attempt + 1));
                } catch (InterruptedException ie) {
                    Thread.currentThread().interrupt();
                    break;
                }
            }
            if (db == null) throw last != null ? last
                    : new SQLiteException("failed to open database: " + hostPath);
            if (busyTimeoutMs > 0) {
                try {
                    db.execSQL("PRAGMA busy_timeout=" + busyTimeoutMs);
                } catch (Throwable ignored) {
                }
            }
            if (wal) {
                try {
                    db.enableWriteAheadLogging();
                } catch (Throwable ignored) {
                }
            }
            return db;
        }
    }

    private static void closeDatabase(SQLiteDatabase db) {
        if (db == null) return;
        try {
            // Guest close() 可能发生在外层事务未结束时；宿主连接池会保留
            // "in use" 的写连接并持续持有文件锁，导致后续打开的
            // PRAGMA journal_mode 永久 SQLITE_BUSY。先回滚全部未结束事务
            // （宿主端可能残留多层嵌套深度）。
            int guard = 0;
            while (db.isOpen() && db.inTransaction() && guard++ < 64) {
                db.endTransaction();
            }
        } catch (Throwable ignored) {
        }
        try {
            if (db.isOpen()) db.close();
        } catch (Throwable ignored) {
        }
    }

    private static boolean isBusyOrLocked(SQLiteException e) {
        String message = e.getMessage();
        if (message == null) return false;
        String lower = message.toLowerCase(java.util.Locale.ROOT);
        return lower.contains("locked") || lower.contains("busy");
    }

    private static void bindArgs(SQLiteStatement statement, Object[] args) {
        if (args == null) return;
        for (int i = 0; i < args.length; i++) {
            int index = i + 1;
            Object value = args[i];
            if (value == null) {
                statement.bindNull(index);
            } else if (value instanceof Long || value instanceof Integer
                    || value instanceof Short || value instanceof Byte) {
                statement.bindLong(index, ((Number) value).longValue());
            } else if (value instanceof Double || value instanceof Float) {
                statement.bindDouble(index, ((Number) value).doubleValue());
            } else if (value instanceof byte[]) {
                statement.bindBlob(index, (byte[]) value);
            } else {
                statement.bindString(index, String.valueOf(value));
            }
        }
    }

    private static void encodeCursorValue(Out out, Cursor cursor, int index) {
        int type = cursor.getType(index);
        switch (type) {
            case Cursor.FIELD_TYPE_NULL:
                out.u8(VAL_NULL);
                break;
            case Cursor.FIELD_TYPE_INTEGER:
                out.u8(VAL_INTEGER);
                out.i64(cursor.getLong(index));
                break;
            case Cursor.FIELD_TYPE_FLOAT:
                out.u8(VAL_FLOAT);
                out.f64(cursor.getDouble(index));
                break;
            case Cursor.FIELD_TYPE_STRING:
                out.u8(VAL_STRING);
                out.utf8(cursor.getString(index));
                break;
            case Cursor.FIELD_TYPE_BLOB:
                out.u8(VAL_BLOB);
                out.blob(cursor.getBlob(index));
                break;
            default:
                out.u8(VAL_NULL);
                break;
        }
    }

    private static String[] toStringArray(Object[] args) {
        if (args == null) return null;
        String[] out = new String[args.length];
        for (int i = 0; i < args.length; i++) {
            Object v = args[i];
            if (v == null) out[i] = null;
            else if (v instanceof byte[]) out[i] = new String((byte[]) v, StandardCharsets.UTF_8);
            else if (v instanceof Double || v instanceof Float) out[i] = String.valueOf(v);
            else out[i] = String.valueOf(v);
        }
        return out;
    }

    private static String exceptionDescriptor(Throwable t) {
        if (t instanceof SQLiteConstraintException) {
            return "Landroid/database/sqlite/SQLiteConstraintException;";
        }
        if (t instanceof SQLiteFullException) {
            return "Landroid/database/sqlite/SQLiteFullException;";
        }
        if (t instanceof SQLiteException) {
            return "Landroid/database/sqlite/SQLiteException;";
        }
        if (t instanceof IllegalArgumentException) {
            return "Ljava/lang/IllegalArgumentException;";
        }
        if (t instanceof IllegalStateException) {
            return "Ljava/lang/IllegalStateException;";
        }
        if (t instanceof UnsupportedOperationException) {
            return "Ljava/lang/UnsupportedOperationException;";
        }
        return "Landroid/database/sqlite/SQLiteException;";
    }

    private static byte[] error(Throwable t) {
        Out out = new Out();
        out.i32(1);
        out.utf8(exceptionDescriptor(t));
        String message = t.getMessage();
        if (message == null || message.isEmpty()) message = t.getClass().getName();
        out.utf8(message);
        return out.toByteArray();
    }

    // ---- little-endian wire codec ----

    private static final class In {
        private final byte[] data;
        private int pos;

        In(byte[] data) {
            this.data = data == null ? new byte[0] : data;
        }

        private void need(int n) {
            if (n < 0 || pos + n > data.length) {
                throw new IllegalArgumentException("truncated SQLite bridge payload");
            }
        }

        int u8() {
            need(1);
            return data[pos++] & 0xff;
        }

        int i32() {
            need(4);
            int v = (data[pos] & 0xff)
                    | ((data[pos + 1] & 0xff) << 8)
                    | ((data[pos + 2] & 0xff) << 16)
                    | ((data[pos + 3] & 0xff) << 24);
            pos += 4;
            return v;
        }

        long i64() {
            need(8);
            long v = 0;
            for (int i = 0; i < 8; i++) {
                v |= (long) (data[pos + i] & 0xff) << (i * 8);
            }
            pos += 8;
            return v;
        }

        double f64() {
            return Double.longBitsToDouble(i64());
        }

        String utf8() {
            int len = i32();
            if (len < 0) return null;
            need(len);
            String s = new String(data, pos, len, StandardCharsets.UTF_8);
            pos += len;
            return s;
        }

        byte[] blob() {
            int len = i32();
            if (len < 0) return null;
            return bytesExact(len);
        }

        byte[] bytesExact(int len) {
            need(len);
            byte[] out = new byte[len];
            System.arraycopy(data, pos, out, 0, len);
            pos += len;
            return out;
        }

        Object value() {
            int type = u8();
            switch (type) {
                case VAL_NULL:
                    return null;
                case VAL_INTEGER:
                    return i64();
                case VAL_FLOAT:
                    return f64();
                case VAL_STRING:
                    return utf8();
                case VAL_BLOB:
                    return blob();
                default:
                    throw new IllegalArgumentException("bad SQLite value tag " + type);
            }
        }

        Object[] values() {
            int count = i32();
            if (count < 0) return null;
            Object[] out = new Object[count];
            for (int i = 0; i < count; i++) out[i] = value();
            return out;
        }

        ContentValues contentValues() {
            int count = i32();
            if (count < 0) return null;
            ContentValues cv = new ContentValues();
            for (int i = 0; i < count; i++) {
                String key = utf8();
                Object value = value();
                if (value == null) cv.putNull(key);
                else if (value instanceof Long) cv.put(key, (Long) value);
                else if (value instanceof Double) cv.put(key, (Double) value);
                else if (value instanceof String) cv.put(key, (String) value);
                else if (value instanceof byte[]) cv.put(key, (byte[]) value);
                else cv.put(key, String.valueOf(value));
            }
            return cv;
        }
    }

    private static final class Out {
        private final ByteArrayOutputStream bytes;

        Out() {
            bytes = new ByteArrayOutputStream(128);
        }

        static Out ok() {
            Out out = new Out();
            out.i32(0);
            return out;
        }

        void u8(int v) {
            bytes.write(v & 0xff);
        }

        void i32(int v) {
            bytes.write(v & 0xff);
            bytes.write((v >>> 8) & 0xff);
            bytes.write((v >>> 16) & 0xff);
            bytes.write((v >>> 24) & 0xff);
        }

        void i64(long v) {
            for (int i = 0; i < 8; i++) {
                bytes.write((int) ((v >>> (i * 8)) & 0xff));
            }
        }

        void f64(double v) {
            i64(Double.doubleToLongBits(v));
        }

        void utf8(String s) {
            if (s == null) {
                i32(-1);
                return;
            }
            byte[] data = s.getBytes(StandardCharsets.UTF_8);
            i32(data.length);
            bytes.write(data, 0, data.length);
        }

        void blob(byte[] data) {
            if (data == null) {
                i32(-1);
                return;
            }
            i32(data.length);
            bytes.write(data, 0, data.length);
        }

        byte[] toByteArray() {
            return bytes.toByteArray();
        }
    }
}